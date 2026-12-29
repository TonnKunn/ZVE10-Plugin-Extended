#ifndef ZVP_TIMELAPSE_H
#define ZVP_TIMELAPSE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* ============================================================================
 * ZV-E10 内置定时连拍 / 延时摄影 (Intervalometer / Time-lapse)
 *
 * 非阻塞状态机（运行于 UI 主线程 tick）：
 *   IDLE -> DELAY (开机/启动倒计时 0..10s)
 *        -> SHOOT_PRESS (触发 BT 遥控快门 S2)
 *        -> SHOOT_WAIT_EXP (等待 exposure_seq 递增，<=1500ms)
 *        -> SHOOT_RELEASE (保持 >=80ms 后释放遥控快门)
 *        -> WAIT_WRITE (等待 write_still_seq 写卡完成，<=8000ms)
 *        -> [已达目标张数则回到 IDLE；否则进入 WAIT_INTERVAL 至 shot_start_ms + interval]
 *        -> 下一轮 SHOOT_PRESS ...
 * ========================================================================== */

#define ZVP_TL_CFG_PATH           "/setting/zvp/zvp_timelapse.cfg"
#define ZVP_TL_CFG_MAGIC          0x5A56544Cu /* "ZVTL" */
#define ZVP_TL_CFG_VERSION        1u

#define ZVP_TL_S2_HOLD_MS         80u
#define ZVP_TL_EXP_TIMEOUT_MS     1500u
#define ZVP_TL_WRITE_TIMEOUT_MS   8000u

typedef enum zvp_tl_state {
    ZVP_TL_IDLE = 0,
    ZVP_TL_DELAY,
    ZVP_TL_SHOOT_PRESS,
    ZVP_TL_SHOOT_WAIT_EXP,
    ZVP_TL_SHOOT_RELEASE,
    ZVP_TL_WAIT_WRITE,
    ZVP_TL_WAIT_INTERVAL
} zvp_tl_state_t;

typedef enum zvp_tl_err {
    ZVP_TL_ERR_NONE = 0,
    ZVP_TL_ERR_IN_PLAYBACK,
    ZVP_TL_ERR_RECORDING,
    ZVP_TL_ERR_CONFLICT_ACTIVE,
    ZVP_TL_ERR_SHUTTER_FAILED,
    ZVP_TL_ERR_EXP_TIMEOUT,
    ZVP_TL_ERR_WRITE_TIMEOUT,
    ZVP_TL_ERR_USER_CANCEL,
    ZVP_TL_ERR_PLAYBACK_ENTER,
    ZVP_TL_ERR_RECORDING_START
} zvp_tl_err_t;

typedef struct zvp_tl_config {
    uint16_t interval_sec; /* 1..300s */
    uint16_t shot_count;   /* 0=无限(∞), >0=目标张数 */
    uint8_t  delay_sec;    /* 启动前延时: 0/2/5/10s */
} zvp_tl_config_t;

typedef struct zvp_tl_platform_ops {
    int      (*trigger_shutter)(bool s1_down, bool s2_down, bool is_release_edge);
    uint32_t (*get_write_still_seq)(void);
    uint32_t (*get_exposure_seq)(void);
    bool     (*is_playback_open)(void);
    bool     (*is_movie_recording)(void);
    bool     (*is_other_shooting_active)(void);
    int      (*read_file)(const char *path, void *buf, size_t max_len, size_t *out_len);
    int      (*write_file)(const char *path, const void *buf, size_t len);
    void     (*log_msg)(const char *msg);
} zvp_tl_platform_ops_t;

typedef struct zvp_tl_ctx {
    bool                  initialized;
    zvp_tl_platform_ops_t ops;
    zvp_tl_config_t       cfg;

    zvp_tl_state_t state;
    zvp_tl_err_t   last_err;
    bool           finished_ok;
    bool           shutter_pressed;

    uint32_t shots_done;
    uint32_t base_write_seq;
    uint32_t base_exp_seq;
    uint64_t state_enter_ms;
    uint64_t shot_start_ms;
    uint32_t last_shown_sec;
} zvp_tl_ctx_t;

void zvp_tl_default_config(zvp_tl_config_t *cfg);
void zvp_tl_sanitize_config(zvp_tl_config_t *cfg);
void zvp_tl_init(zvp_tl_ctx_t *ctx, const zvp_tl_platform_ops_t *ops);
void zvp_tl_set_config(zvp_tl_ctx_t *ctx, const zvp_tl_config_t *cfg);
void zvp_tl_step_interval(zvp_tl_ctx_t *ctx, int delta);
void zvp_tl_step_shots(zvp_tl_ctx_t *ctx, int delta);
void zvp_tl_step_delay(zvp_tl_ctx_t *ctx, int delta);

int  zvp_tl_start(zvp_tl_ctx_t *ctx, uint64_t now_ms);
int  zvp_tl_cancel(zvp_tl_ctx_t *ctx, zvp_tl_err_t err);
bool zvp_tl_tick(zvp_tl_ctx_t *ctx, uint64_t now_ms);
bool zvp_tl_is_active(const zvp_tl_ctx_t *ctx);

uint32_t    zvp_tl_remaining_ms(const zvp_tl_ctx_t *ctx, uint64_t now_ms);
const char *zvp_tl_state_name(zvp_tl_state_t st);
const char *zvp_tl_err_name(zvp_tl_err_t err);

#ifdef __cplusplus
}
#endif

#endif /* ZVP_TIMELAPSE_H */
