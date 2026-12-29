#include "zvp_ui_internal.h"
#if ZVP_FEAT_TIMELAPSE

#define ZVP_TL_SUB_ROW_COUNT 4

typedef struct zvp_tl_sub_ctx {
    lv_obj_t *root;
    lv_obj_t *btn_back;
    lv_obj_t *lbl_head_info;
    lv_obj_t *lbl_status;

    zvp_ui_pm_row_t rows[ZVP_TL_SUB_ROW_COUNT];
    int             editing_row;
    void          (*on_exit)(zvp_ui_t *ui);
} zvp_tl_sub_ctx_t;

typedef struct zvp_tl_hud_ctx {
    lv_obj_t *win;
    lv_obj_t *lbl_progress;
    lv_obj_t *btn_exit;
    lv_obj_t *lbl_exit;
} zvp_tl_hud_ctx_t;

static zvp_tl_sub_ctx_t s_tl;
static zvp_tl_hud_ctx_t s_tl_hud;

static void tl_format_interval(uint16_t sec, char *buf, size_t cap)
{
    if (!buf || cap == 0u) return;
    if (sec >= 60u && (sec % 60u) == 0u) {
        snprintf(buf, cap, "%um (%us)", (unsigned)(sec / 60u), (unsigned)sec);
    } else {
        snprintf(buf, cap, "%us", (unsigned)sec);
    }
}

static void tl_format_shots(uint16_t shots, char *buf, size_t cap)
{
    if (!buf || cap == 0u) return;
    if (shots == 0u) {
        snprintf(buf, cap, "%s",
                 ZVP_TR("无限", "Unlimited", "Vô hạn", "無制限", "ไม่จำกัด", "Tak terbatas", "無限"));
    } else {
        snprintf(buf, cap, "%u", (unsigned)shots);
    }
}

static void tl_format_shots_short(uint16_t shots, char *buf, size_t cap)
{
    if (!buf || cap == 0u) return;
    if (shots == 0u) {
        snprintf(buf, cap, "%s",
                 ZVP_TR("无限", "Cont", "Max", "無制限", "ไม่จำกัด", "Kont", "無限"));
    } else {
        snprintf(buf, cap, "%u", (unsigned)shots);
    }
}

void zvp_ui_tl_toggle_start(zvp_runtime_t *rt, const char *src)
{
    if (!rt) {
        return;
    }
    if (zvp_tl_is_active(&rt->tl)) {
        (void)zvp_tl_cancel(&rt->tl, ZVP_TL_ERR_USER_CANCEL);
        zvp_logf("[tl] stopped by %s", src ? src : "?");
        zvp_ui_refresh(&rt->ui);
        zvp_ui_sync_overlay(&rt->ui);
        return;
    }
    int rc = zvp_tl_start(&rt->tl, zvp_monotonic_ms());
    if (rc == 0) {
        zvp_logf("[tl] started by %s", src ? src : "?");
        rt->input.menu_visible = false;
        zvp_ui_set_visible(&rt->ui, false);
    } else {
        zvp_logf("[tl] start refused by %s rc=%d err=%s(%d)",
                 src ? src : "?", rc,
                 zvp_tl_err_name(rt->tl.last_err), (int)rt->tl.last_err);
        zvp_ui_refresh(&rt->ui);
    }
}

static void tl_apply_step(zvp_runtime_t *rt, uint32_t row, int delta, const char *src)
{
    if (!rt || row >= 3u || zvp_tl_is_active(&rt->tl)) {
        return;
    }
    if (row == 0u) {
        zvp_tl_step_interval(&rt->tl, delta);
    } else if (row == 1u) {
        zvp_tl_step_shots(&rt->tl, delta);
    } else {
        zvp_tl_step_delay(&rt->tl, delta);
    }
    zvp_logf("[tl] %s row=%u -> int=%us shots=%u delay=%us",
             src ? src : "?", (unsigned)row,
             (unsigned)rt->tl.cfg.interval_sec,
             (unsigned)rt->tl.cfg.shot_count,
             (unsigned)rt->tl.cfg.delay_sec);
    zvp_ui_refresh(&rt->ui);
}

static void on_tl_back_clicked(lv_event_t *e)
{
    (void)e;
    zvp_runtime_t *rt = zvp_runtime_get();
    if (!rt) return;
    s_tl.editing_row = -1;
    for (int i = 0; i < ZVP_TL_SUB_ROW_COUNT; ++i) {
        zvp_ui_set_row_editing(s_tl.rows[i].row, false);
    }
    if (s_tl.on_exit) s_tl.on_exit(&rt->ui);
}

static void on_tl_minus_clicked(lv_event_t *e)
{
    uint32_t row_idx = (uint32_t)(uintptr_t)lv_event_get_user_data(e);
    zvp_runtime_t *rt = zvp_runtime_get();
    if (!rt || row_idx >= 3u) return;
    zvp_ui_set_focus_obj(&rt->ui, s_tl.rows[row_idx].row);
    tl_apply_step(rt, row_idx, -1, "touch_minus");
}

static void on_tl_plus_clicked(lv_event_t *e)
{
    uint32_t row_idx = (uint32_t)(uintptr_t)lv_event_get_user_data(e);
    zvp_runtime_t *rt = zvp_runtime_get();
    if (!rt || row_idx >= 3u) return;
    zvp_ui_set_focus_obj(&rt->ui, s_tl.rows[row_idx].row);
    tl_apply_step(rt, row_idx, 1, "touch_plus");
}

static void on_tl_row_clicked(lv_event_t *e)
{
    uint32_t row_idx = (uint32_t)(uintptr_t)lv_event_get_user_data(e);
    zvp_runtime_t *rt = zvp_runtime_get();
    if (!rt || row_idx >= ZVP_TL_SUB_ROW_COUNT) return;
    zvp_ui_set_focus_obj(&rt->ui, s_tl.rows[row_idx].row);
    if (row_idx < 3u) {
        tl_apply_step(rt, row_idx, 1, "touch_row");
    } else {
        zvp_ui_tl_toggle_start(rt, "touch_row");
    }
}

void zvp_ui_tl_subpage_build(zvp_ui_t *ui, lv_obj_t *parent,
                             void (*on_exit)(zvp_ui_t *ui))
{
    (void)ui;
    memset(&s_tl, 0, sizeof(s_tl));
    s_tl.editing_row = -1;
    s_tl.root = parent;
    s_tl.on_exit = on_exit;

    (void)zvp_ui_make_m1_subhead(parent,
                                 ZVP_TR("延时摄影设置", "Timelapse Config", "Cấu hình Timelapse", "タイムラプス設定", "ตั้งค่าไทม์แลปส์", "Atur Timelapse", "延時攝影設定"),
                                 on_tl_back_clicked, NULL,
                                 &s_tl.btn_back, &s_tl.lbl_head_info);

    lv_obj_t *st_bar = lv_obj_create(parent);
    lv_obj_set_pos(st_bar, 16, 66);
    lv_obj_set_size(st_bar, 608, 34);
    lv_obj_set_style_bg_color(st_bar, ZVP_COLOR_M1_CARD, 0);
    lv_obj_set_style_bg_opa(st_bar, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(st_bar, 1, 0);
    lv_obj_set_style_border_color(st_bar, ZVP_COLOR_M1_BORDER, 0);
    lv_obj_set_style_radius(st_bar, 4, 0);
    lv_obj_set_style_pad_all(st_bar, 0, 0);
    lv_obj_clear_flag(st_bar, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);
    s_tl.lbl_status = zvp_ui_make_label(st_bar, "", &zvp_font_zh18, ZVP_COLOR_TEXT_SUB);
    lv_obj_set_pos(s_tl.lbl_status, 12, 7);
    lv_obj_set_width(s_tl.lbl_status, 584);
    lv_label_set_long_mode(s_tl.lbl_status, LV_LABEL_LONG_CLIP);

    lv_obj_t *list = lv_obj_create(parent);
    lv_obj_set_pos(list, 16, 106);
    lv_obj_set_size(list, 608, 314);
    lv_obj_set_style_bg_opa(list, 0, 0);
    lv_obj_set_style_border_width(list, 0, 0);
    lv_obj_set_style_pad_all(list, 0, 0);
    lv_obj_set_style_pad_row(list, 7, 0);
    lv_obj_set_flex_flow(list, LV_FLEX_FLOW_COLUMN);
    zvp_ui_style_scrollbar_3px(list);
    lv_obj_add_flag(list, LV_OBJ_FLAG_SCROLLABLE);

    static const char *const k_titles[ZVP_TL_SUB_ROW_COUNT] = {
        ZVP_TR("拍摄间隔", "Interval", "Khoảng cách", "撮影間隔", "ช่วงเวลา", "Interval", "拍攝間隔"),
        ZVP_TR("拍摄张数", "Shot Count", "Số tấm", "撮影枚数", "จำนวนภาพ", "Jumlah Foto", "拍攝張數"),
        ZVP_TR("启动延时", "Start Delay", "Độ trễ", "開始遅延", "หน่วงเริ่ม", "Jeda Awal", "啟動延時"),
        ZVP_TR("启动 / 停止", "Start / Stop", "Bắt đầu / Dừng", "開始 / 停止", "เริ่ม / หยุด", "Mulai / Henti", "啟動 / 停止"),
    };

    for (uint32_t i = 0u; i < ZVP_TL_SUB_ROW_COUNT; ++i) {
        zvp_ui_make_m1_pm_row(list, k_titles[i],
                              on_tl_minus_clicked, on_tl_plus_clicked,
                              (void *)(uintptr_t)i, &s_tl.rows[i]);
        lv_obj_add_event_cb(s_tl.rows[i].row, on_tl_row_clicked,
                            LV_EVENT_CLICKED, (void *)(uintptr_t)i);
        if (i == 3u) {
            lv_obj_add_flag(s_tl.rows[i].btn_minus, LV_OBJ_FLAG_HIDDEN);
            lv_obj_add_flag(s_tl.rows[i].btn_plus, LV_OBJ_FLAG_HIDDEN);
            lv_obj_set_pos(s_tl.rows[i].lbl_val, 230, 14);
            lv_obj_set_width(s_tl.rows[i].lbl_val, 352);
        }
    }
}

void zvp_ui_tl_subpage_refresh(zvp_ui_t *ui, const zvp_runtime_t *rt)
{
    (void)ui;
    if (!rt || !s_tl.rows[0].row) return;
    const zvp_tl_ctx_t *tl = &rt->tl;
    bool active = zvp_tl_is_active(tl);

    if (s_tl.lbl_head_info) {
        char hb[64], sh[24];
        tl_format_shots_short(tl->cfg.shot_count, sh, sizeof(sh));
        if (active) {
            snprintf(hb, sizeof(hb), "%u/%s", (unsigned)tl->shots_done, sh);
        } else {
            snprintf(hb, sizeof(hb), "%us · %s", (unsigned)tl->cfg.interval_sec, sh);
        }
        zvp_ui_set_label_if_changed(s_tl.lbl_head_info, hb);
    }

    if (s_tl.lbl_status) {
        char sb[160];
        lv_color_t col = ZVP_COLOR_TEXT_SUB;
        if (active) {
            uint32_t rem_s = (zvp_tl_remaining_ms(tl, zvp_monotonic_ms()) + 999u) / 1000u;
            snprintf(sb, sizeof(sb),
                     ZVP_TR("拍摄中: 已拍 %u · 下张 %us", "Running: %u shot(s) · next %us",
                            "Đang chạy: %u · tiếp %us", "動作中: %u 枚 · 次 %us",
                            "กำลังถ่าย: %u · ถัดไป %us", "Berjalan: %u · berikut %us",
                            "拍攝中: 已拍 %u · 下張 %us"),
                     (unsigned)tl->shots_done, (unsigned)rem_s);
            col = ZVP_COLOR_EDIT_GREEN;
        } else if (tl->finished_ok) {
            snprintf(sb, sizeof(sb),
                     ZVP_TR("已完成: 共拍摄 %u 张", "Finished: %u shot(s) captured",
                            "Hoàn tất: %u tấm", "完了: %u 枚撮影",
                            "เสร็จสิ้น: ถ่ายแล้ว %u ภาพ", "Selesai: %u foto",
                            "已完成: 共拍攝 %u 張"),
                     (unsigned)tl->shots_done);
            col = ZVP_COLOR_EDIT_GREEN;
        } else if (tl->last_err != ZVP_TL_ERR_NONE && tl->last_err != ZVP_TL_ERR_USER_CANCEL) {
            snprintf(sb, sizeof(sb), "%s: %s",
                     ZVP_TR("已中止", "Stopped", "Đã dừng", "停止", "หยุดแล้ว", "Dihentikan", "已中止"),
                     zvp_tl_err_name(tl->last_err));
            col = ZVP_COLOR_FOCUS_AMBER;
        } else {
            snprintf(sb, sizeof(sb), "%s",
                     ZVP_TR("建议切入 MF 手动对焦与 M 档后再启动延时连拍",
                            "Recommended: set MF and Manual exposure before starting",
                            "Khuyên dùng MF và chế độ M trước khi bắt đầu",
                            "開始前にMFとMモード設定を推奨",
                            "แนะนำให้ตั้ง MF และโหมด M ก่อนเริ่ม",
                            "Disarankan: atur MF dan mode M sebelum mulai",
                            "建議切入 MF 手動對焦與 M 檔後再啟動延時連拍"));
        }
        zvp_ui_set_label_if_changed(s_tl.lbl_status, sb);
        lv_obj_set_style_text_color(s_tl.lbl_status, col, 0);
    }

    char vbuf[48];
    tl_format_interval(tl->cfg.interval_sec, vbuf, sizeof(vbuf));
    zvp_ui_set_label_if_changed(s_tl.rows[0].lbl_val, vbuf);
    lv_obj_set_style_text_color(s_tl.rows[0].lbl_val, ZVP_COLOR_FOCUS_AMBER, 0);

    tl_format_shots(tl->cfg.shot_count, vbuf, sizeof(vbuf));
    zvp_ui_set_label_if_changed(s_tl.rows[1].lbl_val, vbuf);
    lv_obj_set_style_text_color(s_tl.rows[1].lbl_val, ZVP_COLOR_FOCUS_AMBER, 0);

    snprintf(vbuf, sizeof(vbuf), "%us", (unsigned)tl->cfg.delay_sec);
    zvp_ui_set_label_if_changed(s_tl.rows[2].lbl_val, vbuf);
    lv_obj_set_style_text_color(s_tl.rows[2].lbl_val, ZVP_COLOR_FOCUS_AMBER, 0);

    if (active) {
        zvp_ui_set_label_if_changed(s_tl.rows[3].lbl_val,
                                    ZVP_TR("停止拍摄 >", "Stop >", "Dừng >", "停止 >", "หยุด >", "Henti >", "停止拍攝 >"));
        lv_obj_set_style_text_color(s_tl.rows[3].lbl_val, ZVP_COLOR_DANGER_RED, 0);
    } else {
        zvp_ui_set_label_if_changed(s_tl.rows[3].lbl_val,
                                    ZVP_TR("立即启动 >", "Start >", "Bắt đầu >", "開始 >", "เริ่ม >", "Mulai >", "立即啟動 >"));
        lv_obj_set_style_text_color(s_tl.rows[3].lbl_val, ZVP_COLOR_EDIT_GREEN, 0);
    }
}

lv_obj_t *zvp_ui_tl_subpage_initial_focus(void)
{
    return s_tl.rows[0].row ? s_tl.rows[0].row : s_tl.btn_back;
}

bool zvp_ui_tl_subpage_on_key(zvp_ui_t *ui, zvp_runtime_t *rt, uint32_t act_mask)
{
    if (!ui || !rt || !s_tl.rows[0].row) return false;

    if (s_tl.editing_row >= 0 && s_tl.editing_row < 3) {
        int r = s_tl.editing_row;
        if (act_mask & (ZVP_ACT_NAV_LEFT | ZVP_ACT_NAV_DOWN | ZVP_ACT_DIAL_PREV)) {
            tl_apply_step(rt, (uint32_t)r, -1, "key_edit");
            return true;
        }
        if (act_mask & (ZVP_ACT_NAV_RIGHT | ZVP_ACT_NAV_UP | ZVP_ACT_DIAL_NEXT)) {
            tl_apply_step(rt, (uint32_t)r, 1, "key_edit");
            return true;
        }
        if (act_mask & ZVP_ACT_NAV_ENTER) {
            zvp_ui_set_row_editing(s_tl.rows[r].row, false);
            s_tl.editing_row = -1;
            return true;
        }
        return true;
    }

    lv_obj_t *cur = ui->focused_obj;
    if (cur == s_tl.btn_back) {
        if (act_mask & (ZVP_ACT_NAV_ENTER | ZVP_ACT_NAV_LEFT)) {
            if (s_tl.on_exit) s_tl.on_exit(ui);
            return true;
        }
        if (act_mask & (ZVP_ACT_NAV_DOWN | ZVP_ACT_DIAL_NEXT | ZVP_ACT_NAV_RIGHT)) {
            zvp_ui_set_focus_obj(ui, s_tl.rows[0].row);
            return true;
        }
        return true;
    }

    int cur_idx = 0;
    for (int i = 0; i < ZVP_TL_SUB_ROW_COUNT; ++i) {
        if (cur == s_tl.rows[i].row) {
            cur_idx = i;
            break;
        }
    }

    if (act_mask & (ZVP_ACT_NAV_UP | ZVP_ACT_DIAL_PREV)) {
        if (cur_idx == 0) zvp_ui_set_focus_obj(ui, s_tl.btn_back);
        else zvp_ui_set_focus_obj(ui, s_tl.rows[cur_idx - 1].row);
        return true;
    }
    if (act_mask & (ZVP_ACT_NAV_DOWN | ZVP_ACT_DIAL_NEXT)) {
        if (cur_idx + 1 < ZVP_TL_SUB_ROW_COUNT) {
            zvp_ui_set_focus_obj(ui, s_tl.rows[cur_idx + 1].row);
        }
        return true;
    }
    if (act_mask & ZVP_ACT_NAV_LEFT) {
        if (s_tl.on_exit) s_tl.on_exit(ui);
        return true;
    }
    if (act_mask & (ZVP_ACT_NAV_ENTER | ZVP_ACT_NAV_RIGHT)) {
        if (cur_idx < 3) {
            if (act_mask & ZVP_ACT_NAV_ENTER) {
                s_tl.editing_row = cur_idx;
                zvp_ui_set_row_editing(s_tl.rows[cur_idx].row, true);
            } else {
                tl_apply_step(rt, (uint32_t)cur_idx, 1, "key");
            }
        } else {
            zvp_ui_tl_toggle_start(rt, "key_row");
        }
        return true;
    }
    return false;
}

static void on_tl_hud_exit_clicked(lv_event_t *e)
{
    (void)e;
    zvp_runtime_t *rt = zvp_runtime_get();
    if (!rt) return;
    if (zvp_tl_is_active(&rt->tl)) {
        (void)zvp_tl_cancel(&rt->tl, ZVP_TL_ERR_USER_CANCEL);
        zvp_logf("[tl] hud stop clicked");
        zvp_ui_refresh(&rt->ui);
        zvp_ui_sync_overlay(&rt->ui);
    }
}

void zvp_ui_tl_hud_build(zvp_ui_t *ui, lv_obj_t *scr)
{
    (void)ui;
    memset(&s_tl_hud, 0, sizeof(s_tl_hud));

    s_tl_hud.win = lv_obj_create(scr);
    lv_obj_set_pos(s_tl_hud.win, ZVP_FBRK_HUD_X, ZVP_FBRK_HUD_Y);
    lv_obj_set_size(s_tl_hud.win, ZVP_FBRK_HUD_W, ZVP_FBRK_HUD_H);
    lv_obj_set_style_bg_color(s_tl_hud.win, ZVP_COLOR_BG_BLACK, 0);
    lv_obj_set_style_bg_opa(s_tl_hud.win, ZVP_UI_OPA_B1_DEEP, 0);
    lv_obj_set_style_border_width(s_tl_hud.win, 1, 0);
    lv_obj_set_style_border_color(s_tl_hud.win, ZVP_COLOR_WHITE, 0);
    lv_obj_set_style_border_opa(s_tl_hud.win, ZVP_UI_OPA_B1_DIVIDER, 0);
    lv_obj_set_style_radius(s_tl_hud.win, 0, 0);
    lv_obj_set_style_shadow_width(s_tl_hud.win, 0, 0);
    lv_obj_set_style_pad_all(s_tl_hud.win, 0, 0);
    lv_obj_clear_flag(s_tl_hud.win, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_flag(s_tl_hud.win, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_event_cb(s_tl_hud.win, on_tl_hud_exit_clicked, LV_EVENT_CLICKED, NULL);

    s_tl_hud.lbl_progress = zvp_ui_make_label(s_tl_hud.win, "", &zvp_font_zh20, ZVP_COLOR_WHITE);
    lv_obj_set_pos(s_tl_hud.lbl_progress, 12, 9);
    lv_obj_set_width(s_tl_hud.lbl_progress, 288);
    lv_label_set_long_mode(s_tl_hud.lbl_progress, LV_LABEL_LONG_CLIP);

    (void)zvp_ui_make_divider(s_tl_hud.win, 304, 6, 1, 30, ZVP_UI_OPA_B1_DIVIDER);

    s_tl_hud.btn_exit = lv_button_create(s_tl_hud.win);
    lv_obj_set_pos(s_tl_hud.btn_exit, 306, 1);
    lv_obj_set_size(s_tl_hud.btn_exit, 92, 40);
    zvp_ui_style_frameless_item(s_tl_hud.btn_exit);
    lv_obj_add_event_cb(s_tl_hud.btn_exit, on_tl_hud_exit_clicked, LV_EVENT_CLICKED, NULL);
    s_tl_hud.lbl_exit = zvp_ui_make_label(s_tl_hud.btn_exit,
                                          ZVP_TR("停止(OK)", "Stop(OK)", "Dừng(OK)", "停止(OK)", "หยุด(OK)", "Henti(OK)", "停止(OK)"),
                                          &zvp_font_zh18, ZVP_COLOR_DANGER_RED);
    lv_obj_center(s_tl_hud.lbl_exit);

    lv_obj_add_flag(s_tl_hud.win, LV_OBJ_FLAG_HIDDEN);
}

void zvp_ui_tl_hud_refresh(zvp_ui_t *ui, const zvp_runtime_t *rt)
{
    (void)ui;
    if (!rt || !s_tl_hud.lbl_progress) return;
    const zvp_tl_ctx_t *tl = &rt->tl;
    uint32_t rem_s = (zvp_tl_remaining_ms(tl, zvp_monotonic_ms()) + 999u) / 1000u;
    char pbuf[64];
    if (tl->state == ZVP_TL_DELAY) {
        snprintf(pbuf, sizeof(pbuf),
                 ZVP_TR("延时准备 %us", "Timelapse in %us", "Timelapse %us", "開始まで %us", "เริ่มใน %us", "Mulai %us", "延時準備 %us"),
                 (unsigned)rem_s);
    } else if (tl->cfg.shot_count == 0u) {
        snprintf(pbuf, sizeof(pbuf),
                 ZVP_TR("延时 %u · 下张 %us", "Timelapse %u · %us", "Chụp %u · %us", "連写 %u · 次%us", "ถ่าย %u · %us", "Foto %u · %us", "延時 %u · 下張 %us"),
                 (unsigned)tl->shots_done, (unsigned)rem_s);
    } else {
        snprintf(pbuf, sizeof(pbuf),
                 ZVP_TR("延时 %u/%u · %us", "Timelapse %u/%u · %us", "Chụp %u/%u · %us", "連写 %u/%u · %us", "ถ่าย %u/%u · %us", "Foto %u/%u · %us", "延時 %u/%u · %us"),
                 (unsigned)tl->shots_done, (unsigned)tl->cfg.shot_count, (unsigned)rem_s);
    }
    zvp_ui_set_label_if_changed(s_tl_hud.lbl_progress, pbuf);
}

void zvp_ui_tl_hud_sync(zvp_ui_t *ui, bool show_hud)
{
    (void)ui;
    if (!s_tl_hud.win) return;
    if (show_hud) {
        zvp_ui_tl_hud_refresh(ui, zvp_runtime_get());
        lv_obj_clear_flag(s_tl_hud.win, LV_OBJ_FLAG_HIDDEN);
    } else {
        lv_obj_add_flag(s_tl_hud.win, LV_OBJ_FLAG_HIDDEN);
    }
}

bool zvp_ui_tl_hud_on_key(zvp_ui_t *ui, zvp_runtime_t *rt, uint32_t act_mask)
{
    (void)ui;
    if (!rt || !(act_mask & ZVP_ACT_NAV_ENTER)) return false;
    if (zvp_tl_is_active(&rt->tl)) {
        (void)zvp_tl_cancel(&rt->tl, ZVP_TL_ERR_USER_CANCEL);
        zvp_logf("[tl] hud stop by OK key");
        zvp_ui_refresh(&rt->ui);
        zvp_ui_sync_overlay(&rt->ui);
        return true;
    }
    return false;
}

void zvp_ui_tl_format_summary(const zvp_runtime_t *rt, char *buf, size_t cap, bool *out_active)
{
    if (!rt || !buf || cap == 0u) return;
    const zvp_tl_ctx_t *tl = &rt->tl;
    bool active = zvp_tl_is_active(tl);
    if (out_active) *out_active = active;
    char sh[24];
    tl_format_shots_short(tl->cfg.shot_count, sh, sizeof(sh));
    if (active) {
        snprintf(buf, cap,
                 ZVP_TR("拍摄中 %u/%s · %us", "Running %u/%s · %us", "Chạy %u/%s · %us", "撮影中 %u/%s · %us", "ถ่าย %u/%s · %us", "Jalan %u/%s · %us", "拍攝中 %u/%s · %us"),
                 (unsigned)tl->shots_done, sh, (unsigned)tl->cfg.interval_sec);
    } else {
        snprintf(buf, cap, "%us · %s", (unsigned)tl->cfg.interval_sec, sh);
    }
}

void zvp_ui_tl_reset_state(void)
{
    s_tl.editing_row = -1;
    for (int i = 0; i < ZVP_TL_SUB_ROW_COUNT; ++i) {
        zvp_ui_set_row_editing(s_tl.rows[i].row, false);
    }
}

#endif /* ZVP_FEAT_TIMELAPSE */
