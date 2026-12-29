#include "zvp_timelapse.h"

#include <errno.h>
#include <stdio.h>
#include <string.h>

static const uint16_t k_tl_intervals[] = {
    1u, 2u, 3u, 4u, 5u, 8u, 10u, 15u, 20u, 30u, 45u, 60u, 90u, 120u, 180u, 300u
};
static const uint16_t k_tl_shots[] = {
    10u, 20u, 30u, 50u, 100u, 150u, 200u, 300u, 500u, 999u, 0u
};
static const uint8_t k_tl_delays[] = {
    0u, 2u, 5u, 10u
};

#define TL_INT_CNT   (sizeof(k_tl_intervals) / sizeof(k_tl_intervals[0]))
#define TL_SHOT_CNT  (sizeof(k_tl_shots) / sizeof(k_tl_shots[0]))
#define TL_DELAY_CNT (sizeof(k_tl_delays) / sizeof(k_tl_delays[0]))

typedef struct zvp_tl_cfg_disk {
    uint32_t magic;
    uint16_t version;
    uint16_t interval_sec;
    uint16_t shot_count;
    uint8_t  delay_sec;
    uint8_t  reserved;
    uint32_t checksum;
} zvp_tl_cfg_disk_t;

static uint32_t tl_cfg_checksum(const zvp_tl_cfg_disk_t *d)
{
    return d->magic ^ ((uint32_t)d->version << 16u) ^
           ((uint32_t)d->interval_sec * 0x9E3779B1u) ^
           ((uint32_t)d->shot_count << 8u) ^ (uint32_t)d->delay_sec;
}

static void tl_log(const zvp_tl_ctx_t *ctx, const char *msg)
{
    if (ctx && ctx->ops.log_msg && msg) {
        ctx->ops.log_msg(msg);
    }
}

static uint32_t tl_read_write_seq(const zvp_tl_ctx_t *ctx)
{
    return (ctx && ctx->ops.get_write_still_seq) ? ctx->ops.get_write_still_seq() : 0u;
}

static uint32_t tl_read_exp_seq(const zvp_tl_ctx_t *ctx)
{
    return (ctx && ctx->ops.get_exposure_seq) ? ctx->ops.get_exposure_seq() : 0u;
}

static void tl_release_shutter_if_held(zvp_tl_ctx_t *ctx)
{
    if (ctx && ctx->shutter_pressed && ctx->ops.trigger_shutter) {
        int rc = ctx->ops.trigger_shutter(false, false, true);
        char logb[96];
        snprintf(logb, sizeof(logb), "[tl] force release BT shutter rc=%d", rc);
        tl_log(ctx, logb);
        ctx->shutter_pressed = false;
    }
}

static size_t find_u16_idx(const uint16_t *arr, size_t n, uint16_t val, size_t def_idx)
{
    for (size_t i = 0u; i < n; ++i) {
        if (arr[i] == val) {
            return i;
        }
    }
    return def_idx;
}

static size_t find_u8_idx(const uint8_t *arr, size_t n, uint8_t val, size_t def_idx)
{
    for (size_t i = 0u; i < n; ++i) {
        if (arr[i] == val) {
            return i;
        }
    }
    return def_idx;
}

static void tl_cfg_load(zvp_tl_ctx_t *ctx)
{
    zvp_tl_default_config(&ctx->cfg);
    if (!ctx->ops.read_file) {
        return;
    }
    zvp_tl_cfg_disk_t d;
    memset(&d, 0, sizeof(d));
    size_t got = 0u;
    if (ctx->ops.read_file(ZVP_TL_CFG_PATH, &d, sizeof(d), &got) != 0) {
        return;
    }
    if (got == sizeof(d) && d.magic == ZVP_TL_CFG_MAGIC &&
        d.version == ZVP_TL_CFG_VERSION && d.checksum == tl_cfg_checksum(&d)) {
        ctx->cfg.interval_sec = d.interval_sec;
        ctx->cfg.shot_count = d.shot_count;
        ctx->cfg.delay_sec = d.delay_sec;
        zvp_tl_sanitize_config(&ctx->cfg);
    }
}

static void tl_cfg_save(const zvp_tl_ctx_t *ctx)
{
    if (!ctx || !ctx->ops.write_file) {
        return;
    }
    zvp_tl_cfg_disk_t d;
    memset(&d, 0, sizeof(d));
    d.magic = ZVP_TL_CFG_MAGIC;
    d.version = ZVP_TL_CFG_VERSION;
    d.interval_sec = ctx->cfg.interval_sec;
    d.shot_count = ctx->cfg.shot_count;
    d.delay_sec = ctx->cfg.delay_sec;
    d.checksum = tl_cfg_checksum(&d);
    (void)ctx->ops.write_file(ZVP_TL_CFG_PATH, &d, sizeof(d));
}

void zvp_tl_default_config(zvp_tl_config_t *cfg)
{
    if (!cfg) return;
    cfg->interval_sec = 5u;
    cfg->shot_count = 100u;
    cfg->delay_sec = 2u;
}

void zvp_tl_sanitize_config(zvp_tl_config_t *cfg)
{
    if (!cfg) return;
    if (cfg->interval_sec < 1u) cfg->interval_sec = 1u;
    if (cfg->interval_sec > 300u) cfg->interval_sec = 300u;
    if (cfg->shot_count > 999u) cfg->shot_count = 999u;
    if (cfg->delay_sec > 10u) cfg->delay_sec = 10u;
}

void zvp_tl_init(zvp_tl_ctx_t *ctx, const zvp_tl_platform_ops_t *ops)
{
    if (!ctx) return;
    memset(ctx, 0, sizeof(*ctx));
    if (ops) {
        ctx->ops = *ops;
    }
    ctx->initialized = true;
    tl_cfg_load(ctx);
}

void zvp_tl_set_config(zvp_tl_ctx_t *ctx, const zvp_tl_config_t *cfg)
{
    if (!ctx || !cfg) return;
    ctx->cfg = *cfg;
    zvp_tl_sanitize_config(&ctx->cfg);
    tl_cfg_save(ctx);
}

void zvp_tl_step_interval(zvp_tl_ctx_t *ctx, int delta)
{
    if (!ctx || zvp_tl_is_active(ctx)) return;
    size_t idx = find_u16_idx(k_tl_intervals, TL_INT_CNT, ctx->cfg.interval_sec, 4u);
    int next = ((int)idx + delta % (int)TL_INT_CNT + (int)TL_INT_CNT) % (int)TL_INT_CNT;
    ctx->cfg.interval_sec = k_tl_intervals[next];
    tl_cfg_save(ctx);
}

void zvp_tl_step_shots(zvp_tl_ctx_t *ctx, int delta)
{
    if (!ctx || zvp_tl_is_active(ctx)) return;
    size_t idx = find_u16_idx(k_tl_shots, TL_SHOT_CNT, ctx->cfg.shot_count, 4u);
    int next = ((int)idx + delta % (int)TL_SHOT_CNT + (int)TL_SHOT_CNT) % (int)TL_SHOT_CNT;
    ctx->cfg.shot_count = k_tl_shots[next];
    tl_cfg_save(ctx);
}

void zvp_tl_step_delay(zvp_tl_ctx_t *ctx, int delta)
{
    if (!ctx || zvp_tl_is_active(ctx)) return;
    size_t idx = find_u8_idx(k_tl_delays, TL_DELAY_CNT, ctx->cfg.delay_sec, 1u);
    int next = ((int)idx + delta % (int)TL_DELAY_CNT + (int)TL_DELAY_CNT) % (int)TL_DELAY_CNT;
    ctx->cfg.delay_sec = k_tl_delays[next];
    tl_cfg_save(ctx);
}

bool zvp_tl_is_active(const zvp_tl_ctx_t *ctx)
{
    return ctx && ctx->initialized && ctx->state != ZVP_TL_IDLE;
}

int zvp_tl_cancel(zvp_tl_ctx_t *ctx, zvp_tl_err_t err)
{
    if (!ctx || !ctx->initialized) {
        return -EINVAL;
    }
    zvp_tl_state_t prev = ctx->state;
    bool was_active = (prev != ZVP_TL_IDLE);
    tl_release_shutter_if_held(ctx);
    ctx->state = ZVP_TL_IDLE;
    ctx->last_err = err;
    ctx->finished_ok = false;
    ctx->last_shown_sec = 0u;
    if (was_active || err != ZVP_TL_ERR_NONE) {
        char logb[128];
        snprintf(logb, sizeof(logb), "[tl] cancel from=%s err=%s(%d) done=%u",
                 zvp_tl_state_name(prev), zvp_tl_err_name(err), (int)err,
                 (unsigned)ctx->shots_done);
        tl_log(ctx, logb);
    }
    return 0;
}

int zvp_tl_start(zvp_tl_ctx_t *ctx, uint64_t now_ms)
{
    if (!ctx || !ctx->initialized) {
        return -EINVAL;
    }
    if (ctx->state != ZVP_TL_IDLE) {
        return -EBUSY;
    }
    if (ctx->ops.is_other_shooting_active && ctx->ops.is_other_shooting_active()) {
        ctx->last_err = ZVP_TL_ERR_CONFLICT_ACTIVE;
        tl_log(ctx, "[tl] start refused: other shooting tool active");
        return -EBUSY;
    }
    if (ctx->ops.is_playback_open && ctx->ops.is_playback_open()) {
        ctx->last_err = ZVP_TL_ERR_IN_PLAYBACK;
        tl_log(ctx, "[tl] start refused: playback open");
        return -EPERM;
    }
    if (ctx->ops.is_movie_recording && ctx->ops.is_movie_recording()) {
        ctx->last_err = ZVP_TL_ERR_RECORDING;
        tl_log(ctx, "[tl] start refused: movie recording");
        return -EPERM;
    }
    if (!ctx->ops.trigger_shutter) {
        ctx->last_err = ZVP_TL_ERR_SHUTTER_FAILED;
        return -ENOSYS;
    }

    zvp_tl_sanitize_config(&ctx->cfg);
    ctx->shots_done = 0u;
    ctx->finished_ok = false;
    ctx->last_err = ZVP_TL_ERR_NONE;
    ctx->shutter_pressed = false;
    ctx->state_enter_ms = now_ms;
    ctx->shot_start_ms = now_ms;
    ctx->last_shown_sec = 0u;
    ctx->state = (ctx->cfg.delay_sec > 0u) ? ZVP_TL_DELAY : ZVP_TL_SHOOT_PRESS;

    char logb[128];
    snprintf(logb, sizeof(logb), "[tl] start interval=%us shots=%u delay=%us",
             (unsigned)ctx->cfg.interval_sec,
             (unsigned)ctx->cfg.shot_count,
             (unsigned)ctx->cfg.delay_sec);
    tl_log(ctx, logb);
    return 0;
}

uint32_t zvp_tl_remaining_ms(const zvp_tl_ctx_t *ctx, uint64_t now_ms)
{
    if (!ctx || !ctx->initialized) return 0u;
    if (ctx->state == ZVP_TL_DELAY) {
        uint64_t target = ctx->state_enter_ms + (uint64_t)ctx->cfg.delay_sec * 1000u;
        return (now_ms < target) ? (uint32_t)(target - now_ms) : 0u;
    }
    if (ctx->state == ZVP_TL_WAIT_INTERVAL) {
        uint64_t target = ctx->shot_start_ms + (uint64_t)ctx->cfg.interval_sec * 1000u;
        return (now_ms < target) ? (uint32_t)(target - now_ms) : 0u;
    }
    return 0u;
}

bool zvp_tl_tick(zvp_tl_ctx_t *ctx, uint64_t now_ms)
{
    if (!ctx || !ctx->initialized || ctx->state == ZVP_TL_IDLE) {
        return false;
    }

    if (ctx->ops.is_playback_open && ctx->ops.is_playback_open()) {
        (void)zvp_tl_cancel(ctx, ZVP_TL_ERR_PLAYBACK_ENTER);
        return true;
    }
    if (ctx->ops.is_movie_recording && ctx->ops.is_movie_recording()) {
        (void)zvp_tl_cancel(ctx, ZVP_TL_ERR_RECORDING_START);
        return true;
    }

    zvp_tl_state_t prev = ctx->state;
    uint64_t elapsed = (now_ms >= ctx->state_enter_ms) ? (now_ms - ctx->state_enter_ms) : 0u;
    uint32_t exp_seq = tl_read_exp_seq(ctx);
    uint32_t write_seq = tl_read_write_seq(ctx);

    switch (ctx->state) {
    case ZVP_TL_DELAY: {
        uint64_t target_ms = (uint64_t)ctx->cfg.delay_sec * 1000u;
        if (elapsed >= target_ms) {
            ctx->state = ZVP_TL_SHOOT_PRESS;
            ctx->state_enter_ms = now_ms;
        }
        break;
    }

    case ZVP_TL_SHOOT_PRESS:
        ctx->shot_start_ms = now_ms;
        ctx->base_exp_seq = exp_seq;
        ctx->base_write_seq = write_seq;
        if (!ctx->ops.trigger_shutter) {
            (void)zvp_tl_cancel(ctx, ZVP_TL_ERR_SHUTTER_FAILED);
            break;
        }
        {
            int rc = ctx->ops.trigger_shutter(false, true, false);
            if (rc != 0) {
                char logb[96];
                snprintf(logb, sizeof(logb), "[tl] shutter press failed rc=%d", rc);
                tl_log(ctx, logb);
                (void)zvp_tl_cancel(ctx, ZVP_TL_ERR_SHUTTER_FAILED);
                break;
            }
        }
        ctx->shutter_pressed = true;
        ctx->state = ZVP_TL_SHOOT_WAIT_EXP;
        ctx->state_enter_ms = now_ms;
        break;

    case ZVP_TL_SHOOT_WAIT_EXP:
        if (exp_seq != ctx->base_exp_seq) {
            ctx->state = ZVP_TL_SHOOT_RELEASE;
            ctx->state_enter_ms = now_ms;
        } else if (elapsed >= ZVP_TL_EXP_TIMEOUT_MS) {
            (void)zvp_tl_cancel(ctx, ZVP_TL_ERR_EXP_TIMEOUT);
        }
        break;

    case ZVP_TL_SHOOT_RELEASE:
        if (elapsed >= ZVP_TL_S2_HOLD_MS) {
            if (ctx->ops.trigger_shutter) {
                (void)ctx->ops.trigger_shutter(false, false, true);
            }
            ctx->shutter_pressed = false;
            ctx->state = ZVP_TL_WAIT_WRITE;
            ctx->state_enter_ms = now_ms;
        }
        break;

    case ZVP_TL_WAIT_WRITE:
        if (write_seq != ctx->base_write_seq) {
            ctx->shots_done++;
            char logb[96];
            snprintf(logb, sizeof(logb), "[tl] shot complete %u/%u",
                     (unsigned)ctx->shots_done, (unsigned)ctx->cfg.shot_count);
            tl_log(ctx, logb);
            if (ctx->cfg.shot_count > 0u && ctx->shots_done >= (uint32_t)ctx->cfg.shot_count) {
                ctx->state = ZVP_TL_IDLE;
                ctx->last_err = ZVP_TL_ERR_NONE;
                ctx->finished_ok = true;
                ctx->last_shown_sec = 0u;
                tl_log(ctx, "[tl] sequence finished");
            } else {
                uint64_t next_due = ctx->shot_start_ms + (uint64_t)ctx->cfg.interval_sec * 1000u;
                if (now_ms >= next_due) {
                    ctx->state = ZVP_TL_SHOOT_PRESS;
                } else {
                    ctx->state = ZVP_TL_WAIT_INTERVAL;
                }
                ctx->state_enter_ms = now_ms;
            }
        } else if (elapsed >= ZVP_TL_WRITE_TIMEOUT_MS) {
            (void)zvp_tl_cancel(ctx, ZVP_TL_ERR_WRITE_TIMEOUT);
        }
        break;

    case ZVP_TL_WAIT_INTERVAL: {
        uint64_t next_due = ctx->shot_start_ms + (uint64_t)ctx->cfg.interval_sec * 1000u;
        if (now_ms >= next_due) {
            ctx->state = ZVP_TL_SHOOT_PRESS;
            ctx->state_enter_ms = now_ms;
        }
        break;
    }

    case ZVP_TL_IDLE:
    default:
        break;
    }

    if (ctx->state != prev) {
        ctx->last_shown_sec = 0u;
        return true;
    }
    if (ctx->state == ZVP_TL_DELAY || ctx->state == ZVP_TL_WAIT_INTERVAL) {
        uint32_t rem_sec = (zvp_tl_remaining_ms(ctx, now_ms) + 999u) / 1000u;
        if (rem_sec != ctx->last_shown_sec) {
            ctx->last_shown_sec = rem_sec;
            return true;
        }
    }
    return false;
}

const char *zvp_tl_state_name(zvp_tl_state_t st)
{
    switch (st) {
    case ZVP_TL_IDLE:          return "IDLE";
    case ZVP_TL_DELAY:         return "DELAY";
    case ZVP_TL_SHOOT_PRESS:   return "PRESS";
    case ZVP_TL_SHOOT_WAIT_EXP:return "WAIT_EXP";
    case ZVP_TL_SHOOT_RELEASE: return "RELEASE";
    case ZVP_TL_WAIT_WRITE:    return "WAIT_WRITE";
    case ZVP_TL_WAIT_INTERVAL: return "WAIT_INT";
    default:                   return "?";
    }
}

const char *zvp_tl_err_name(zvp_tl_err_t err)
{
    switch (err) {
    case ZVP_TL_ERR_NONE:            return "OK";
    case ZVP_TL_ERR_IN_PLAYBACK:     return "IN_PLAYBACK";
    case ZVP_TL_ERR_RECORDING:       return "RECORDING";
    case ZVP_TL_ERR_CONFLICT_ACTIVE: return "CONFLICT";
    case ZVP_TL_ERR_SHUTTER_FAILED:  return "SHUTTER_FAIL";
    case ZVP_TL_ERR_EXP_TIMEOUT:     return "EXP_TIMEOUT";
    case ZVP_TL_ERR_WRITE_TIMEOUT:   return "WRITE_TIMEOUT";
    case ZVP_TL_ERR_USER_CANCEL:     return "USER_CANCEL";
    case ZVP_TL_ERR_PLAYBACK_ENTER:  return "PLAYBACK_ENTER";
    case ZVP_TL_ERR_RECORDING_START: return "REC_START";
    default:                         return "ERR";
    }
}
