#include "zvp_ui_internal.h"
#include "zvp_focus_bracket.h"

#define ZVP_FB_SUB_ROW_COUNT 8

typedef struct zvp_fb_sub_ctx {
    lv_obj_t           *root;
    lv_obj_t           *btn_back;
    zvp_ui_v2_subrow_t  rows[ZVP_FB_SUB_ROW_COUNT];
    lv_obj_t           *status_box;
    lv_obj_t           *status_lbl;
    void              (*on_exit)(zvp_ui_t *ui);
} zvp_fb_sub_ctx_t;

typedef struct zvp_fb_hud_ctx {
    lv_obj_t *win;
    lv_obj_t *lbl_progress;
    lv_obj_t *btn_stop;
    lv_obj_t *lbl_stop;
} zvp_fb_hud_ctx_t;

static zvp_fb_sub_ctx_t s_fb;
static zvp_fb_hud_ctx_t s_fb_hud;

static void trigger_fb_cfg_step(zvp_runtime_t *rt, uint32_t row_idx, int delta, const char *src)
{
    if (!rt || row_idx >= ZVP_FB_SUB_ROW_COUNT) {
        return;
    }
    zvp_fb_ctx_t *fb = &rt->fb;
    if (zvp_fb_is_running(fb)) {
        return;
    }
    uint64_t now = zvp_monotonic_ms();
    zvp_fb_config_t cfg = fb->cfg;

    switch (row_idx) {
    case 0u: { /* 增量档位 1..10 */
        int v = (int)cfg.step_size + delta;
        if (v < (int)ZVP_FB_STEP_MIN) v = (int)ZVP_FB_STEP_MAX;
        if (v > (int)ZVP_FB_STEP_MAX) v = (int)ZVP_FB_STEP_MIN;
        cfg.step_size = (uint8_t)v;
        zvp_fb_set_config(fb, &cfg);
        break;
    }
    case 1u: { /* 拍摄张数 2..299 */
        int v = (int)cfg.shot_count + delta;
        if (delta > 1 || delta < -1) {
            if (v < (int)ZVP_FB_SHOTS_MIN) v = (int)ZVP_FB_SHOTS_MIN;
            if (v > (int)ZVP_FB_SHOTS_MAX) v = (int)ZVP_FB_SHOTS_MAX;
        } else {
            if (v < (int)ZVP_FB_SHOTS_MIN) v = (int)ZVP_FB_SHOTS_MAX;
            if (v > (int)ZVP_FB_SHOTS_MAX) v = (int)ZVP_FB_SHOTS_MIN;
        }
        cfg.shot_count = (uint16_t)v;
        zvp_fb_set_config(fb, &cfg);
        break;
    }
    case 2u: /* 包围顺序 */
        cfg.order = (cfg.order == ZVP_FB_ORDER_0_MINUS_PLUS)
                  ? ZVP_FB_ORDER_0_TO_PLUS
                  : ZVP_FB_ORDER_0_MINUS_PLUS;
        zvp_fb_set_config(fb, &cfg);
        break;
    case 3u: { /* 稳定延时 100..2000ms (步进 100ms) */
        int v = (int)cfg.settle_ms + delta * 100;
        if (v < (int)ZVP_FB_SETTLE_MIN_MS) v = (int)ZVP_FB_SETTLE_MAX_MS;
        if (v > (int)ZVP_FB_SETTLE_MAX_MS) v = (int)ZVP_FB_SETTLE_MIN_MS;
        cfg.settle_ms = (uint16_t)v;
        zvp_fb_set_config(fb, &cfg);
        break;
    }
    case 4u: /* 自动切 MF */
        cfg.auto_switch_mf = !cfg.auto_switch_mf;
        zvp_fb_set_config(fb, &cfg);
        break;
    case 5u: /* 快门方式 */
        cfg.shutter_mode = (cfg.shutter_mode == ZVP_FB_SHUTTER_INPUT_KEY)
                         ? ZVP_FB_SHUTTER_MODEL_EXEC
                         : ZVP_FB_SHUTTER_INPUT_KEY;
        zvp_fb_set_config(fb, &cfg);
        break;
    case 6u: { /* 单步微调测试: - 近端 Near, + 远端 Far */
        zvp_fb_dir_t test_dir = (delta < 0) ? ZVP_FB_DIR_FAR_TO_NEAR : ZVP_FB_DIR_NEAR_TO_FAR;
        (void)zvp_fb_manual_step_once(fb, test_dir, now);
        zvp_ui_refresh(&rt->ui);
        return;
    }
    default:
        return;
    }

    zvp_runtime_save_prefs();
    zvp_logf("[fb] %s row=%u step=%u shots=%u settle=%u",
             src ? src : "?", (unsigned)row_idx,
             (unsigned)fb->cfg.step_size, (unsigned)fb->cfg.shot_count,
             (unsigned)fb->cfg.settle_ms);
    zvp_ui_refresh(&rt->ui);
}

static void trigger_fb_start_stop(zvp_runtime_t *rt, const char *src)
{
    if (!rt) return;
    if (zvp_fb_is_running(&rt->fb)) {
        (void)zvp_fb_stop(&rt->fb, false, ZVP_FB_ERR_NONE);
        zvp_logf("[fb] stop(%s)", src ? src : "?");
        zvp_ui_refresh(&rt->ui);
        zvp_ui_sync_overlay(&rt->ui);
        return;
    }
#if ZVP_FEAT_DOUBLE_EXP
    if (zvp_dexp_is_active(&rt->dexp)) {
        zvp_logf("[fb] start refused(%s): double exposure active", src ? src : "?");
        zvp_ui_refresh(&rt->ui);
        return;
    }
#endif
#if ZVP_FEAT_FILM_BRACKET
    if (zvp_fbrk_is_active(&rt->fbrk)) {
        zvp_logf("[fb] start refused(%s): film bracket active", src ? src : "?");
        zvp_ui_refresh(&rt->ui);
        return;
    }
#endif
    zvp_fb_ack_finished(&rt->fb);
    (void)zvp_fb_start(&rt->fb, zvp_monotonic_ms());
    if (zvp_fb_is_running(&rt->fb)) {
        rt->input.menu_visible = false;
        zvp_ui_set_visible(&rt->ui, false);
    } else {
        zvp_ui_refresh(&rt->ui);
    }
}

static void on_fb_back_clicked(lv_event_t *e)
{
    (void)e;
    zvp_runtime_t *rt = zvp_runtime_get();
    if (rt && s_fb.on_exit) {
        s_fb.on_exit(&rt->ui);
    }
}

static void on_fb_sub_press(void *ud)
{
    uint32_t row_idx = (uint32_t)(uintptr_t)ud;
    zvp_runtime_t *rt = zvp_runtime_get();
    if (!rt || row_idx >= ZVP_FB_SUB_ROW_COUNT) return;
    zvp_ui_set_focus_obj(&rt->ui, s_fb.rows[row_idx].row);
    if (row_idx == 0u) {
        trigger_fb_start_stop(rt, "sub_start");
    } else {
        trigger_fb_cfg_step(rt, row_idx - 1u, 1, "sub_press");
    }
}

static void on_fb_sub_cycle(int delta, void *ud)
{
    uint32_t row_idx = (uint32_t)(uintptr_t)ud;
    zvp_runtime_t *rt = zvp_runtime_get();
    if (!rt || row_idx == 0u || row_idx >= ZVP_FB_SUB_ROW_COUNT) return;
    zvp_ui_set_focus_obj(&rt->ui, s_fb.rows[row_idx].row);
    trigger_fb_cfg_step(rt, row_idx - 1u, delta, "sub_cycle");
}

void zvp_ui_fb_subpage_build(zvp_ui_t *ui, lv_obj_t *parent,
                              void (*on_exit)(zvp_ui_t *ui))
{
    (void)ui;
    memset(&s_fb, 0, sizeof(s_fb));
    s_fb.root = parent;
    s_fb.on_exit = on_exit;

    (void)zvp_ui_v2_subhead_create(
        parent,
        ZVP_TR("对焦包围", "Focus Bracket", "Focus Bracket", "フォーカスブラケット", "ถ่ายคร่อมโฟกัส", "Bracket Fokus", "對焦包圍"),
        on_fb_back_clicked, NULL, &s_fb.btn_back, NULL);

    lv_obj_t *list = zvp_ui_v2_list_create(parent, 0, 45, 640, 304, 6, true);

    zvp_ui_v2_make_subrow(
        list,
        ZVP_TR("启动对焦包围", "Run Focus Bracket", "Chạy Focus Bracket", "フォーカスブラケット開始", "เริ่มถ่ายคร่อมโฟกัส", "Mulai Bracket Fokus", "啟動對焦包圍"),
        ZVP_TR("自动步进对焦环并逐张触发快门", "Auto steps focus & captures stack", "Tự bước nét và chụp liên tiếp", "自動フォーカス移動して連続撮影", "ขยับโฟกัสและถ่ายอัตโนมัติ", "Geser fokus otomatis & potret", "自動步進對焦環並逐張拍攝"),
        ZVP_UI_SUBROW_ACTION, true, on_fb_sub_press, NULL, (void *)(uintptr_t)0u, &s_fb.rows[0]);

    static const char *const k_titles[7] = {
        ZVP_TR("增量步长", "Focus Step", "Bước nét", "ステップ幅", "ระยะก้าว", "Langkah Fokus", "增量步長"),
        ZVP_TR("拍摄张数", "Shot Count", "Số ảnh", "撮影枚数", "จำนวนภาพ", "Jumlah Foto", "拍攝張數"),
        ZVP_TR("包围顺序", "Sequence Order", "Thứ tự", "移動順序", "ลำดับ", "Urutan", "包圍順序"),
        ZVP_TR("拍摄前稳定延时", "Settle Delay", "Độ trễ", "撮影前待機", "หน่วงเวลานิ่ง", "Jeda Stabil", "拍攝前穩定延時"),
        ZVP_TR("自动切换 MF", "Auto Switch MF", "Tự chuyển MF", "自動でMF切替", "สลับ MF อัตโนมัติ", "Auto Ganti MF", "自動切換 MF"),
        ZVP_TR("触发快门方式", "Shutter Mode", "Kiểu màn trập", "シャッター方式", "โหมดชัตเตอร์", "Mode Rana", "觸發快門方式"),
        ZVP_TR("单步测试 (-近/+远)", "Step Test (-N/+F)", "Thử 1 bước (-/+)", "1歩テスト (-近/+遠)", "ทดสอบ 1 ก้าว (-/+)", "Tes (-Dkt/+Jauh)", "單步測試 (-近/+遠)"),
    };

    for (uint32_t i = 0u; i < 7u; ++i) {
        zvp_ui_subrow_kind_t k = (i == 4u) ? ZVP_UI_SUBROW_SWITCH : ZVP_UI_SUBROW_CYCLE;
        zvp_ui_v2_make_subrow(list, k_titles[i], NULL, k, true,
                              on_fb_sub_press, (k == ZVP_UI_SUBROW_CYCLE) ? on_fb_sub_cycle : NULL,
                              (void *)(uintptr_t)(i + 1u), &s_fb.rows[i + 1u]);
    }

    s_fb.status_box = zvp_ui_v2_make_sub_status(parent, &s_fb.status_lbl);
}

void zvp_ui_fb_subpage_refresh(zvp_ui_t *ui, const zvp_runtime_t *rt)
{
    (void)ui;
    if (!rt || !s_fb.rows[0].row) return;
    const zvp_fb_ctx_t *fb = &rt->fb;
    bool running = zvp_fb_is_running(fb);
    bool dexp_on = false;
    bool fbrk_on = false;
#if ZVP_FEAT_DOUBLE_EXP
    dexp_on = zvp_dexp_is_active(&rt->dexp);
#endif
#if ZVP_FEAT_FILM_BRACKET
    fbrk_on = zvp_fbrk_is_active(&rt->fbrk);
#endif
    bool lock_start = !running && (dexp_on || fbrk_on || !fb->lens.has_electronic_lens);

    zvp_ui_v2_subrow_set(&s_fb.rows[0], running, lock_start,
                         running ? ZVP_TR("停止", "Stop", "Dừng", "停止", "หยุด", "Henti", "停止")
                                 : ZVP_TR("启动", "Start", "Bắt đầu", "開始", "เริ่ม", "Mulai", "啟動"),
                         running ? ZVP_UI_TONE_RED : ZVP_UI_TONE_GREEN,
                         (!running && dexp_on) ? ZVP_TR("已锁定: 双重曝光启用中", "Locked: Double Exposure active", "Khoa: Double Exposure dang bat", "ロック中: 多重露光有効", "ล็อก: ภาพซ้อนทำงานอยู่", "Terkunci: Eksposur Ganda aktif", "已鎖定: 雙重曝光啟用中")
                         : (!running && fbrk_on) ? ZVP_TR("已锁定: 胶片包围启用中", "Locked: Film Bracket active", "Khoa: Film Bracket dang bat", "ロック中: フィルムブラケット有効", "ล็อก: คร่อมฟิล์มทำงานอยู่", "Terkunci: Bracket Film aktif", "已鎖定: 膠片包圍啟用中")
                         : (!running && !fb->lens.has_electronic_lens) ? ZVP_TR("未检测到电子触点镜头", "Requires electronic lens", "Cần ống kính điện tử", "電子レンズ必須", "ต้องใช้เลนส์ไฟฟ้า", "Butuh lensa elektronik", "未檢測到電子觸點鏡頭")
                         : NULL);

    char vbuf[40];
    snprintf(vbuf, sizeof(vbuf), "%u / 10", (unsigned)fb->cfg.step_size);
    zvp_ui_v2_subrow_set(&s_fb.rows[1], false, running, vbuf, ZVP_UI_TONE_AMBER, NULL);

    snprintf(vbuf, sizeof(vbuf), ZVP_TR("%u 张", "%u shots", "%u tấm", "%u 枚", "%u ภาพ", "%u foto", "%u 張"), (unsigned)fb->cfg.shot_count);
    zvp_ui_v2_subrow_set(&s_fb.rows[2], false, running, vbuf, ZVP_UI_TONE_AMBER, NULL);

    zvp_ui_v2_subrow_set(&s_fb.rows[3], false, running,
                         (fb->cfg.order == ZVP_FB_ORDER_0_MINUS_PLUS)
                             ? ZVP_TR("0 -> - -> +", "0 -> - -> + (Bi)", "0 -> - -> +", "0 -> - -> +", "0 -> - -> +", "0 -> - -> +", "0 -> - -> +")
                             : ZVP_TR("0 -> + (向远)", "0 -> + (Far)", "0 -> +", "0 -> +", "0 -> +", "0 -> +", "0 -> + (向遠)"),
                         ZVP_UI_TONE_NEUTRAL, NULL);

    snprintf(vbuf, sizeof(vbuf), "%ums", (unsigned)fb->cfg.settle_ms);
    zvp_ui_v2_subrow_set(&s_fb.rows[4], false, running, vbuf, ZVP_UI_TONE_NEUTRAL, NULL);

    zvp_ui_v2_subrow_set(&s_fb.rows[5], fb->cfg.auto_switch_mf, running, NULL, ZVP_UI_TONE_GREEN, NULL);

    zvp_ui_v2_subrow_set(&s_fb.rows[6], false, running,
                         (fb->cfg.shutter_mode == ZVP_FB_SHUTTER_MODEL_EXEC) ? "ModelExec" : "Key Sim",
                         ZVP_UI_TONE_NEUTRAL, NULL);

    zvp_ui_v2_subrow_set(&s_fb.rows[7], false, running || !fb->lens.has_electronic_lens,
                         ZVP_TR("近 / 远", "Near / Far", "Gần / Xa", "近 / 遠", "ใกล้ / ไกล", "Dekat / Jauh", "近 / 遠"),
                         ZVP_UI_TONE_NEUTRAL, NULL);

    if (s_fb.status_box && s_fb.status_lbl) {
        char lb[160];
        zvp_ui_tone_t tone = ZVP_UI_TONE_NEUTRAL;
        if (fb->lens.has_electronic_lens) {
            const char *fmode = !fb->lens.focus_mode_valid ? "--"
                              : (fb->lens.focus_mode == 1 ? "MF" : "AF");
            snprintf(lb, sizeof(lb),
                     ZVP_TR("镜头 (%s %u.%umm) · %s", "Lens OK (%s %u.%umm) · %s",
                            "Ống (%s %u.%umm) · %s", "レンズ (%s %u.%umm) · %s",
                            "เลนส์ (%s %u.%umm) · %s", "Lensa (%s %u.%umm) · %s",
                            "鏡頭 (%s %u.%umm) · %s"),
                     fmode, (unsigned)(fb->lens.focal_x10 / 10u), (unsigned)(fb->lens.focal_x10 % 10u),
                     fb->status_msg[0] ? fb->status_msg : zvp_fb_state_name(fb->state));
            tone = running ? ZVP_UI_TONE_GREEN : ZVP_UI_TONE_NEUTRAL;
        } else {
            snprintf(lb, sizeof(lb), "%s",
                     ZVP_TR("未检测到电子触点镜头 (步进需要电子对焦马达)",
                            "No electronic lens detected",
                            "Không thấy ống kính điện tử",
                            "電子接点レンズ未検出",
                            "ไม่พบเลนส์ไฟฟ้า", "Lensa elektronik tidak terdeteksi", "未檢測到電子觸點鏡頭"));
            tone = ZVP_UI_TONE_AMBER;
        }
        zvp_ui_v2_set_sub_status(s_fb.status_box, s_fb.status_lbl, lb, tone);
    }
}

lv_obj_t *zvp_ui_fb_subpage_initial_focus(void)
{
    return s_fb.rows[0].row ? s_fb.rows[0].row : s_fb.btn_back;
}

bool zvp_ui_fb_subpage_on_key(zvp_ui_t *ui, zvp_runtime_t *rt, uint32_t act_mask)
{
    (void)rt;
    if (!ui || !s_fb.rows[0].row) return false;
    return zvp_ui_v2_sub_on_key(ui, s_fb.btn_back, s_fb.rows, ZVP_FB_SUB_ROW_COUNT,
                                act_mask, s_fb.on_exit);
}

/* ============================================================================
 * 顶部 B1 运行态进度 HUD (165, 14, 310x42)
 * ========================================================================== */

static void on_fb_hud_stop_clicked(lv_event_t *e)
{
    (void)e;
    zvp_runtime_t *rt = zvp_runtime_get();
    if (!rt) return;
    if (zvp_fb_is_running(&rt->fb)) {
        (void)zvp_fb_stop(&rt->fb, false, ZVP_FB_ERR_NONE);
        zvp_logf("[fb] hud stop clicked");
        zvp_ui_refresh(&rt->ui);
        zvp_ui_sync_overlay(&rt->ui);
    }
}

void zvp_ui_fb_hud_build(zvp_ui_t *ui, lv_obj_t *scr)
{
    (void)ui;
    memset(&s_fb_hud, 0, sizeof(s_fb_hud));

    s_fb_hud.win = lv_obj_create(scr);
    lv_obj_set_pos(s_fb_hud.win, ZVP_FB_HUD_X, ZVP_FB_HUD_Y);
    lv_obj_set_size(s_fb_hud.win, ZVP_FB_HUD_W, ZVP_FB_HUD_H);
    lv_obj_set_style_bg_color(s_fb_hud.win, ZVP_COLOR_BG_BLACK, 0);
    lv_obj_set_style_bg_opa(s_fb_hud.win, ZVP_UI_OPA_B1_DEEP, 0);
    lv_obj_set_style_border_width(s_fb_hud.win, 1, 0);
    lv_obj_set_style_border_color(s_fb_hud.win, ZVP_COLOR_WHITE, 0);
    lv_obj_set_style_border_opa(s_fb_hud.win, ZVP_UI_OPA_B1_DIVIDER, 0);
    lv_obj_set_style_radius(s_fb_hud.win, 0, 0);
    lv_obj_set_style_shadow_width(s_fb_hud.win, 0, 0);
    lv_obj_set_style_pad_all(s_fb_hud.win, 0, 0);
    lv_obj_clear_flag(s_fb_hud.win, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_flag(s_fb_hud.win, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_event_cb(s_fb_hud.win, on_fb_hud_stop_clicked, LV_EVENT_CLICKED, NULL);

    s_fb_hud.lbl_progress = zvp_ui_make_label(s_fb_hud.win, "", &zvp_font_zh20, ZVP_COLOR_WHITE);
    lv_obj_set_pos(s_fb_hud.lbl_progress, 12, 9);
    lv_obj_set_width(s_fb_hud.lbl_progress, 198);
    lv_label_set_long_mode(s_fb_hud.lbl_progress, LV_LABEL_LONG_CLIP);

    (void)zvp_ui_make_divider(s_fb_hud.win, 214, 6, 1, 30, ZVP_UI_OPA_B1_DIVIDER);

    s_fb_hud.btn_stop = lv_button_create(s_fb_hud.win);
    lv_obj_set_pos(s_fb_hud.btn_stop, 216, 1);
    lv_obj_set_size(s_fb_hud.btn_stop, 92, 40);
    zvp_ui_style_frameless_item(s_fb_hud.btn_stop);
    lv_obj_add_event_cb(s_fb_hud.btn_stop, on_fb_hud_stop_clicked, LV_EVENT_CLICKED, NULL);
    s_fb_hud.lbl_stop = zvp_ui_make_label(s_fb_hud.btn_stop, ZVP_TR("停止(OK)", "Stop(OK)", "Dừng", "停止(OK)", "หยุด(OK)", "Stop(OK)", "停止(OK)"),
                                          &zvp_font_zh18, ZVP_COLOR_DANGER_RED);
    lv_obj_center(s_fb_hud.lbl_stop);

    lv_obj_add_flag(s_fb_hud.win, LV_OBJ_FLAG_HIDDEN);
}

void zvp_ui_fb_hud_refresh(zvp_ui_t *ui, const zvp_runtime_t *rt)
{
    (void)ui;
    if (!rt || !s_fb_hud.lbl_progress) return;
    char pbuf[48];
    snprintf(pbuf, sizeof(pbuf), ZVP_TR("包围 %u / %u", "Focus %u / %u", "Net %u / %u", "連写 %u / %u", "โฟกัส %u / %u", "Fokus %u / %u", "包圍 %u / %u"),
             (unsigned)rt->fb.shots_done, (unsigned)rt->fb.cfg.shot_count);
    zvp_ui_set_label_if_changed(s_fb_hud.lbl_progress, pbuf);
}

void zvp_ui_fb_hud_sync(zvp_ui_t *ui, bool show_hud)
{
    (void)ui;
    if (!s_fb_hud.win) return;
    if (show_hud) {
        zvp_ui_fb_hud_refresh(ui, zvp_runtime_get());
        lv_obj_clear_flag(s_fb_hud.win, LV_OBJ_FLAG_HIDDEN);
    } else {
        lv_obj_add_flag(s_fb_hud.win, LV_OBJ_FLAG_HIDDEN);
    }
}

bool zvp_ui_fb_hud_on_key(zvp_ui_t *ui, zvp_runtime_t *rt, uint32_t act_mask)
{
    (void)ui;
    if (!rt || !(act_mask & ZVP_ACT_NAV_ENTER)) return false;
    if (zvp_fb_is_running(&rt->fb)) {
        (void)zvp_fb_stop(&rt->fb, false, ZVP_FB_ERR_NONE);
        zvp_logf("[fb] hud stop by OK key");
        zvp_ui_refresh(&rt->ui);
        zvp_ui_sync_overlay(&rt->ui);
        return true;
    }
    return false;
}

void zvp_ui_fb_format_summary(const zvp_runtime_t *rt, char *buf, size_t cap, bool *out_active)
{
    if (!rt || !buf || cap == 0u) return;
    const zvp_fb_ctx_t *fb = &rt->fb;
    bool running = zvp_fb_is_running(fb);
    if (out_active) *out_active = running;
    if (running) {
        snprintf(buf, cap, ZVP_TR("拍摄中: %u / %u 张", "Running: %u / %u", "Đang chụp: %u / %u", "撮影中: %u / %u 枚", "กำลังถ่าย: %u / %u", "Berjalan: %u / %u", "拍攝中: %u / %u 張"),
                 (unsigned)fb->shots_done, (unsigned)fb->cfg.shot_count);
    } else {
        snprintf(buf, sizeof(char) * cap,
                 ZVP_TR("步长 %u · %u 张 · %ums · %s",
                        "Step %u · %u shots · %ums · %s",
                        "Bước %u · %u tấm · %ums · %s",
                        "幅 %u · %u 枚 · %ums · %s",
                        "ก้าว %u · %u ภาพ · %ums · %s", "Lgk %u · %u foto · %ums · %s", "步長 %u · %u 張 · %ums · %s"),
                 (unsigned)fb->cfg.step_size, (unsigned)fb->cfg.shot_count,
                 (unsigned)fb->cfg.settle_ms,
                 fb->lens.has_electronic_lens ? ZVP_TR("镜头就绪", "Lens OK", "Ống OK", "レンズ正常", "เลนส์พร้อม", "Lensa OK", "鏡頭就緒")
                                              : ZVP_TR("无电子镜头", "No E-Lens", "Không ống E", "電子レンズなし", "ไม่มีเลนส์ E", "Tanpa E-Lens", "無電子鏡頭"));
    }
}

void zvp_ui_fb_reset_state(void)
{
}
