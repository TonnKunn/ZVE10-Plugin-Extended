#include "zvp_ui_internal.h"
#if ZVP_FEAT_NATIVE_TOUCH
#include "zvp_menu_touch.h"
#endif

typedef enum {
    ZVP_CTRL_SUB_HOME = 0,
#if ZVP_FEAT_ZOOM_LEVER
    ZVP_CTRL_SUB_PICKER,
#endif
} zvp_ctrl_sub_t;

typedef enum {
    ZVP_CTRL_ROW_ZOOM_W = 0,
    ZVP_CTRL_ROW_ZOOM_T,
    ZVP_CTRL_ROW_MF_SPEED,
    ZVP_CTRL_ROW_DIAL_DIR,
    ZVP_CTRL_ROW_DIAL_CENTER,
    ZVP_CTRL_ROW_C1,
    ZVP_CTRL_ROW_FN_LONG,
    ZVP_CTRL_ROW_SKIP_SQ,
    ZVP_CTRL_ROW_EDGE_SWIPE,
    ZVP_CTRL_ROW_POSE_EDGE,
    ZVP_CTRL_ROW_NATIVE_TOUCH,
} zvp_ctrl_row_kind_t;

#define ZVP_CTRL_MAX_ROWS 11

typedef struct zvp_ctrl_ui_ctx {
    zvp_ctrl_sub_t       submode;
    lv_obj_t            *main_list;
    zvp_ui_v2_row_t      rows[ZVP_CTRL_MAX_ROWS];
    zvp_ctrl_row_kind_t  row_kinds[ZVP_CTRL_MAX_ROWS];
    int                  row_cnt;
    lv_obj_t            *last_main_focus;

#if ZVP_FEAT_ZOOM_LEVER
    lv_obj_t *sub_picker;
    lv_obj_t *btn_pk_back;
    lv_obj_t *lbl_pk_title;
    lv_obj_t *pk_status_box;
    lv_obj_t *pk_status_lbl;
    lv_obj_t *pk_grid_btns[ZVP_ZOOM_FUNC_COUNT];
    lv_obj_t *pk_grid_lbls[ZVP_ZOOM_FUNC_COUNT];
    uint8_t   pk_order[ZVP_ZOOM_FUNC_COUNT];
    int       pk_order_cnt;
    uint8_t   pk_target; /* 0: W 端, 1: T 端 */
#endif
} zvp_ctrl_ui_ctx_t;

static zvp_ctrl_ui_ctx_t s_ctrl;

#if ZVP_FEAT_ZOOM_LEVER
static bool zoom_func_visible(zvp_zoom_func_t func)
{
#if !ZVP_FEAT_SAFETY_SHUTTER
    if (func == ZVP_ZOOM_FUNC_SAFETY_SHUTTER) return false;
#endif
#if !ZVP_FEAT_LUT
    if (func == ZVP_ZOOM_FUNC_LUT_DRAWER) return false;
#endif
#if !ZVP_FEAT_POSE_GUIDE
    if (func == ZVP_ZOOM_FUNC_POSE_GUIDE) return false;
#endif
#if !ZVP_FEAT_REC_LOCK
    if (func == ZVP_ZOOM_FUNC_AWB_LOCK) return false;
#endif
#if !ZVP_FEAT_COLOR_CAL
    if (func == ZVP_ZOOM_FUNC_FALSE_COLOR) return false;
#endif
    return zvp_zoom_func_selectable(func);
}

static const char *zoom_func_ui_label(zvp_zoom_func_t func)
{
    return zvp_zoom_func_label(func, ZVP_TR(ZVP_LABEL_ZH, ZVP_LABEL_EN, ZVP_LABEL_VI, ZVP_LABEL_JA, ZVP_LABEL_TH, ZVP_LABEL_ID, ZVP_LABEL_TW));
}

static const char *zoom_focus_speed_ui_label(uint8_t speed)
{
    return zvp_zoom_focus_speed_label(speed, ZVP_TR(ZVP_LABEL_ZH, ZVP_LABEL_EN, ZVP_LABEL_VI, ZVP_LABEL_JA, ZVP_LABEL_TH, ZVP_LABEL_ID, ZVP_LABEL_TW));
}

static void ctrl_enter_picker(zvp_ui_t *ui, uint8_t target)
{
    s_ctrl.submode = ZVP_CTRL_SUB_PICKER;
    s_ctrl.pk_target = target;
    if (s_ctrl.main_list) lv_obj_add_flag(s_ctrl.main_list, LV_OBJ_FLAG_HIDDEN);
    if (s_ctrl.sub_picker) lv_obj_clear_flag(s_ctrl.sub_picker, LV_OBJ_FLAG_HIDDEN);

    if (s_ctrl.lbl_pk_title) {
        zvp_ui_set_label_if_changed(
            s_ctrl.lbl_pk_title,
            (target == 0u)
                ? ZVP_TR("变焦拨杆 W 端", "Zoom Lever W", "Cần zoom W", "ズームレバー W側", "ก้านซูมฝั่ง W", "Tuas Zoom W", "變焦撥杆 W 端")
                : ZVP_TR("变焦拨杆 T 端", "Zoom Lever T", "Cần zoom T", "ズームレバー T側", "ก้านซูมฝั่ง T", "Tuas Zoom T", "變焦撥杆 T 端"));
    }

    zvp_ui_shell_set_submode(ui, true);
    zvp_ui_refresh(ui);

    zvp_runtime_t *rt = zvp_runtime_get();
    zvp_zoom_func_t cur_f = ZVP_ZOOM_FUNC_STOCK;
    if (rt) {
        cur_f = (target == 0u) ? rt->input.zoom_w_func : rt->input.zoom_t_func;
    }
    lv_obj_t *foc = (s_ctrl.pk_order_cnt > 0) ? s_ctrl.pk_grid_btns[0] : s_ctrl.btn_pk_back;
    for (int i = 0; i < s_ctrl.pk_order_cnt; ++i) {
        if ((zvp_zoom_func_t)s_ctrl.pk_order[i] == cur_f && s_ctrl.pk_grid_btns[i]) {
            foc = s_ctrl.pk_grid_btns[i];
            break;
        }
    }
    if (foc) zvp_ui_set_focus_obj(ui, foc);
}

static void ctrl_exit_picker(zvp_ui_t *ui)
{
    uint8_t tgt = s_ctrl.pk_target;
    s_ctrl.submode = ZVP_CTRL_SUB_HOME;
    if (s_ctrl.sub_picker) lv_obj_add_flag(s_ctrl.sub_picker, LV_OBJ_FLAG_HIDDEN);
    if (s_ctrl.main_list) lv_obj_clear_flag(s_ctrl.main_list, LV_OBJ_FLAG_HIDDEN);
    zvp_ui_shell_set_submode(ui, false);
    zvp_ui_refresh(ui);

    zvp_ctrl_row_kind_t want = (tgt == 0u) ? ZVP_CTRL_ROW_ZOOM_W : ZVP_CTRL_ROW_ZOOM_T;
    for (int i = 0; i < s_ctrl.row_cnt; ++i) {
        if (s_ctrl.row_kinds[i] == want) {
            zvp_ui_set_focus_obj(ui, s_ctrl.rows[i].row);
            return;
        }
    }
    if (s_ctrl.row_cnt > 0) zvp_ui_set_focus_obj(ui, s_ctrl.rows[0].row);
}

static void toggle_dial_option(zvp_runtime_t *rt, int which)
{
    if (!rt) return;
    if (which == 0) {
        rt->input.dial_reverse = !rt->input.dial_reverse;
    } else if (rt->input.dial_center_enabled || zvp_bridge_center_replay_available()) {
        rt->input.dial_center_enabled = !rt->input.dial_center_enabled;
    } else {
        return;
    }
    zvp_runtime_save_prefs();
    zvp_ui_refresh(&rt->ui);
}

static void cycle_zoom_focus_speed(zvp_ui_t *ui, zvp_runtime_t *rt, int delta)
{
    if (!rt) return;
    uint8_t cur = zvp_input_clamp_zoom_focus_speed(rt->input.zoom_focus_speed);
    uint8_t nxt = (uint8_t)((cur + 5u + (delta >= 0 ? 1u : 4u)) % 5u);
    zvp_input_set_zoom_focus_speed(&rt->input, nxt);
    zvp_runtime_save_prefs();
    zvp_logf("ui zoom_focus_speed -> %u", (unsigned)rt->input.zoom_focus_speed);
    if (ui) zvp_ui_refresh(ui);
}
#endif /* ZVP_FEAT_ZOOM_LEVER */

static void trigger_c1_mode_toggle(zvp_runtime_t *rt, const char *src)
{
    if (!rt) return;
    zvp_c1_mode_t next = (rt->input.c1_mode == ZVP_C1_MODE_LONG_PRESS)
                             ? ZVP_C1_MODE_SHORT_EXCLUSIVE
                             : ZVP_C1_MODE_LONG_PRESS;
    zvp_input_set_c1_mode(&rt->input, next);
    zvp_runtime_save_prefs();
    zvp_logf("ui c1_mode(%s) -> %d", src ? src : "?", (int)next);
    zvp_ui_refresh(&rt->ui);
}

static void trigger_skip_sq_toggle(zvp_runtime_t *rt, const char *src)
{
    if (!rt) return;
    bool next = !rt->input.skip_sq_enabled;
    zvp_input_set_skip_sq_enabled(&rt->input, next);
    zvp_runtime_save_prefs();
    zvp_logf("ui skip_sq(%s) -> %d", src ? src : "?", next ? 1 : 0);
    zvp_ui_refresh(&rt->ui);
}

#if ZVP_FEAT_PALETTE || ZVP_FEAT_LUT
static void trigger_fn_long_cycle(zvp_runtime_t *rt, int delta, const char *src)
{
    if (!rt) return;
    static const zvp_fn_long_mode_t k_modes[] = {
        ZVP_FN_LONG_OFF,
#if ZVP_FEAT_LUT
        ZVP_FN_LONG_LUT,
#endif
#if ZVP_FEAT_PALETTE
        ZVP_FN_LONG_PALETTE,
#endif
    };
    const int cnt = (int)(sizeof(k_modes) / sizeof(k_modes[0]));
    int cur = 0;
    for (int i = 0; i < cnt; ++i) {
        if (k_modes[i] == rt->input.fn_long_mode) {
            cur = i;
            break;
        }
    }
    int nxt = (cur + cnt + (delta >= 0 ? 1 : -1)) % cnt;
    zvp_input_set_fn_long_mode(&rt->input, k_modes[nxt]);
    zvp_runtime_save_prefs();
    zvp_logf("ui fn_long(%s) -> mode=%d", src ? src : "?", (int)rt->input.fn_long_mode);
    zvp_ui_refresh(&rt->ui);
}
#endif

#if ZVP_FEAT_LUT
static void trigger_edge_swipe_toggle(zvp_runtime_t *rt, const char *src)
{
    if (!rt) return;
    bool next = !rt->input.edge_swipe_enabled;
    zvp_input_set_edge_swipe_enabled(&rt->input, next);
    zvp_runtime_save_prefs();
    zvp_logf("ui edge_swipe(%s) -> %d", src ? src : "?", next ? 1 : 0);
    zvp_ui_refresh(&rt->ui);
}
#endif

#if ZVP_FEAT_POSE_GUIDE
static void trigger_pose_edge_toggle(zvp_runtime_t *rt, const char *src)
{
    if (!rt) return;
    bool next = !rt->input.pose_edge_swipe_enabled;
    zvp_input_set_pose_edge_swipe_enabled(&rt->input, next);
    zvp_runtime_save_prefs();
    zvp_logf("ui pose_edge_swipe(%s) -> %d", src ? src : "?", next ? 1 : 0);
    zvp_ui_refresh(&rt->ui);
}
#endif

#if ZVP_FEAT_NATIVE_TOUCH
static void trigger_native_touch_toggle(zvp_runtime_t *rt, const char *src)
{
    if (!rt) return;
    bool next = !rt->native_menu_touch_enabled;
    rt->native_menu_touch_enabled = next;
    if (next) {
        zvp_menu_touch_stats_t st;
        zvp_menu_touch_get_stats(&st);
        if (!st.hooks_installed) {
            zvp_menu_touch_ops_t mops;
            if (zvp_bridge_init_menu_touch_ops(&mops) == 0) {
                (void)zvp_menu_touch_init(&mops);
            }
        }
    }
    zvp_menu_touch_set_enabled(next);
    zvp_runtime_save_prefs();
    zvp_logf("ui native_touch(%s) -> %d", src ? src : "?", next ? 1 : 0);
    zvp_ui_refresh(&rt->ui);
}
#endif

static void on_ctrl_row_press(void *ud)
{
    int idx = (int)(intptr_t)ud;
    zvp_runtime_t *rt = zvp_runtime_get();
    if (!rt || idx < 0 || idx >= s_ctrl.row_cnt) return;
    if (s_ctrl.rows[idx].locked) return;

    s_ctrl.last_main_focus = s_ctrl.rows[idx].row;
    zvp_ui_set_focus_obj(&rt->ui, s_ctrl.rows[idx].row);

    switch (s_ctrl.row_kinds[idx]) {
#if ZVP_FEAT_ZOOM_LEVER
    case ZVP_CTRL_ROW_ZOOM_W:      ctrl_enter_picker(&rt->ui, 0u); break;
    case ZVP_CTRL_ROW_ZOOM_T:      ctrl_enter_picker(&rt->ui, 1u); break;
    case ZVP_CTRL_ROW_MF_SPEED:    cycle_zoom_focus_speed(&rt->ui, rt, 1); break;
    case ZVP_CTRL_ROW_DIAL_DIR:    toggle_dial_option(rt, 0); break;
    case ZVP_CTRL_ROW_DIAL_CENTER: toggle_dial_option(rt, 1); break;
#endif
    case ZVP_CTRL_ROW_C1:          trigger_c1_mode_toggle(rt, "ctrl_row"); break;
#if ZVP_FEAT_PALETTE || ZVP_FEAT_LUT
    case ZVP_CTRL_ROW_FN_LONG:     trigger_fn_long_cycle(rt, 1, "ctrl_row"); break;
#endif
    case ZVP_CTRL_ROW_SKIP_SQ:     trigger_skip_sq_toggle(rt, "ctrl_row"); break;
#if ZVP_FEAT_LUT
    case ZVP_CTRL_ROW_EDGE_SWIPE:  trigger_edge_swipe_toggle(rt, "ctrl_row"); break;
#endif
#if ZVP_FEAT_POSE_GUIDE
    case ZVP_CTRL_ROW_POSE_EDGE:   trigger_pose_edge_toggle(rt, "ctrl_row"); break;
#endif
#if ZVP_FEAT_NATIVE_TOUCH
    case ZVP_CTRL_ROW_NATIVE_TOUCH:trigger_native_touch_toggle(rt, "ctrl_row"); break;
#endif
    default: break;
    }
}

#if ZVP_FEAT_ZOOM_LEVER
static void on_pk_back_clicked(lv_event_t *e)
{
    (void)e;
    zvp_runtime_t *rt = zvp_runtime_get();
    if (rt) ctrl_exit_picker(&rt->ui);
}

static void select_pk_item(zvp_ui_t *ui, zvp_runtime_t *rt, uint32_t fidx)
{
    if (!rt || fidx >= ZVP_ZOOM_FUNC_COUNT) return;
    zvp_input_select_zoom_func(&rt->input, s_ctrl.pk_target == 0u, (zvp_zoom_func_t)fidx);
    (void)zvp_runtime_sync_zoom_backup();
    zvp_runtime_save_prefs();
    zvp_logf("ui zoom_remap -> w=%d t=%d", (int)rt->input.zoom_w_func, (int)rt->input.zoom_t_func);
    ctrl_exit_picker(ui);
}

static void on_pk_item_clicked(lv_event_t *e)
{
    uint32_t fidx = (uint32_t)(uintptr_t)lv_event_get_user_data(e);
    zvp_runtime_t *rt = zvp_runtime_get();
    if (rt) select_pk_item(&rt->ui, rt, fidx);
}
#endif

static void on_ctrl_row_locked(void *ud)
{
    int idx = (int)(intptr_t)ud;
    zvp_runtime_t *rt = zvp_runtime_get();
    if (!rt || idx < 0 || idx >= s_ctrl.row_cnt) return;
    s_ctrl.last_main_focus = s_ctrl.rows[idx].row;
    zvp_ui_set_focus_obj(&rt->ui, s_ctrl.rows[idx].row);
    zvp_ui_v2_show_simple_lock(
        &rt->ui,
        ZVP_TR("中键长按暂不可用", "Hold Center Unavailable", "Không khả dụng", "現在利用不可", "ไม่พร้อมใช้งาน", "Tidak Tersedia", "中鍵長按暫不可用"),
        ZVP_TR("当前相机按键映射配置不支持中键回放穿透。", "Center-button replay pass-through is unavailable in this camera setup.", "Không hỗ trợ giữ nút giữa ở cấu hình máy hiện tại.", "現在のカメラ設定では中央長押し中継が利用できません。", "การตั้งค่ากล้องปัจจุบันไม่รองรับการกดกลางค้าง", "Tahan tombol tengah tidak tersedia di konfigurasi ini.", "目前相機按鍵組態不支援中鍵穿透。"),
        ZVP_TR("1. 请改用“变焦拨杆 W / T 端”映射 Mode Dial。", "1. Map Mode Dial to Zoom Lever W or T above instead.", "1. Hãy gán Mode Dial vào cần zoom W / T ở trên.", "1. 上のズームレバー W/T へモードダイヤルを割当ててください。", "1. ใช้ก้านซูม W หรือ T เปิด Mode Dial ด้านบนแทน", "1. Petakan Mode Dial ke Tuas Zoom W / T di atas.", "1. 請改用變焦撥桿 W / T 映射 Mode Dial。"),
        ZVP_TR("2. 确保 Sony 原厂菜单未禁用中键自定义。", "2. Check Sony menu Center Button custom settings.", "2. Kiểm tra tùy chỉnh nút giữa trong Menu máy.", "2. 本体のカスタマイズ設定もご確認ください。", "2. ตรวจสอบการตั้งค่าปุ่มกลางในเมนู Sony", "2. Periksa pengaturan tombol tengah di menu Sony.", "2. 確認原廠選單中鍵自訂設定。"),
        ZVP_TR("提示: 虚拟模式拨盘仍可通过变焦拨杆稳定呼出。", "Note: Virtual Mode Dial remains available via Zoom Lever mapping.", "Lưu ý: Vẫn có thể mở Mode Dial qua cần zoom.", "注意: 仮想ダイヤルはズームレバー割当で常時利用可能です。", "หมายเหตุ: ยังสามารถเรียกวงแหวนโหมดผ่านก้านซูมได้", "Catatan: Mode Dial tetap tersedia lewat Tuas Zoom.", "提示: 仍可透過變焦撥桿呼出虛擬轉盤。"));
}

static void add_ctrl_row(zvp_ctrl_row_kind_t kind, const char *title, const char *sub,
                         bool has_switch, bool has_pill, bool has_chevron)
{
    if (s_ctrl.row_cnt >= ZVP_CTRL_MAX_ROWS) return;
    int idx = s_ctrl.row_cnt++;
    s_ctrl.row_kinds[idx] = kind;
    zvp_ui_v2_make_row(s_ctrl.main_list, title, sub, has_switch, has_pill, has_chevron,
                       true, on_ctrl_row_press, NULL, (void *)(intptr_t)idx,
                       &s_ctrl.rows[idx]);
    if (kind == ZVP_CTRL_ROW_DIAL_CENTER) {
        s_ctrl.rows[idx].on_locked = on_ctrl_row_locked;
    }
}

static void control_build(zvp_ui_t *ui, lv_obj_t *page)
{
    (void)ui;
    memset(&s_ctrl, 0, sizeof(s_ctrl));
    s_ctrl.submode = ZVP_CTRL_SUB_HOME;

    s_ctrl.main_list = zvp_ui_v2_list_create(page, 0, 0, 640, 352, 8, true);

#if ZVP_FEAT_ZOOM_LEVER
    add_ctrl_row(ZVP_CTRL_ROW_ZOOM_W,
                 ZVP_TR("变焦拨杆 W 端", "Zoom Lever W", "Cần zoom W", "ズームレバー W側", "ก้านซูมฝั่ง W", "Tuas Zoom W", "變焦撥杆 W 端"),
                 ZVP_TR("自定义 W 方向单点或长按功能", "Remap W lever action", "Gán chức năng đẩy W", "W側の割当機能を変更", "กำหนดฟังก์ชันฝั่ง W", "Ubah fungsi tuas W", "自訂 W 方向功能"),
                 false, true, true);

    add_ctrl_row(ZVP_CTRL_ROW_ZOOM_T,
                 ZVP_TR("变焦拨杆 T 端", "Zoom Lever T", "Cần zoom T", "ズームレバー T側", "ก้านซูมฝั่ง T", "Tuas Zoom T", "變焦撥杆 T 端"),
                 ZVP_TR("自定义 T 方向单点或长按功能", "Remap T lever action", "Gán chức năng đẩy T", "T側の割当機能を変更", "กำหนดฟังก์ชันฝั่ง T", "Ubah fungsi tuas T", "自訂 T 方向功能"),
                 false, true, true);

    add_ctrl_row(ZVP_CTRL_ROW_MF_SPEED,
                 ZVP_TR("MF 拨杆对焦速度", "MF Zoom Focus Speed", "Tốc độ nét MF", "MF ズーム速度", "ความเร็วโฟกัส MF", "Kecepatan Fokus MF", "MF 撥桿對焦速度"),
                 ZVP_TR("拨杆手动微调对焦马达的驱动速度", "Drive speed when Zoom W/T controls MF", "Tốc độ mô tơ nét khi dùng cần zoom", "レバーでMF駆動する際の速度", "ความเร็วโฟกัสเมื่อใช้ก้านซูม", "Kecepatan fokus lewat tuas zoom", "撥桿手動微調對焦馬達速度"),
                 false, true, false);

    add_ctrl_row(ZVP_CTRL_ROW_DIAL_DIR,
                 ZVP_TR("虚拟拨盘旋转方向", "W / T Dial Direction", "Hướng xoay W / T", "仮想ダイヤル方向", "ทิศทางวงแหวน W / T", "Arah Putar W / T", "虛擬轉盤方向"),
                 ZVP_TR("调整 Mode Dial 模式拨盘翻页手势方向", "Swap Mode Dial W / T cycling order", "Đảo chiều lật Mode Dial", "モードダイヤル送り方向の切替", "สลับทิศทางการเลื่อน Mode Dial", "Balik arah Mode Dial W / T", "調整 Mode Dial 翻頁方向"),
                 false, true, false);

    add_ctrl_row(ZVP_CTRL_ROW_DIAL_CENTER,
                 ZVP_TR("中键长按替换模式", "Hold Center -> Mode Dial", "Giữ giữa -> Mode", "中央長押し -> モード", "กดกลาง -> Mode Dial", "Tahan Tengah -> Mode", "中鍵長按替換模式"),
                 ZVP_TR("无视变焦状态直接呼出虚拟模式拨盘", "Open virtual P/A/S/M mode dial by holding Center", "Giữ nút giữa để mở vòng chọn chế độ", "中央長押しで仮想P/A/S/Mダイヤル", "กดกลางค้างเปิดวงแหวนโหมด P/A/S/M", "Tahan tombol tengah untuk dial mode", "中鍵長按開啟虛擬模式轉盤"),
                 true, false, false);
#endif

    add_ctrl_row(ZVP_CTRL_ROW_C1,
                 ZVP_TR("C1 呼出方式", "C1 Wake Gesture", "Cách bật bằng C1", "C1 呼び出し方式", "วิธีเรียกด้วยปุ่ม C1", "Pemicu Tombol C1", "C1 呼出方式"),
                 ZVP_TR("长按 1 秒不冲突，短按更快打开", "Hold 1s preserves stock C1; Short Tap opens plugin directly", "Giữ 1s hoặc nhấn ngắn mở menu", "1秒長押し / 短押し専有", "กดค้าง 1 วิ หรือกดสั้น", "Tahan 1d / Tekan singkat", "長按 1 秒或短按呼出"),
                 false, true, false);

#if ZVP_FEAT_PALETTE || ZVP_FEAT_LUT
    add_ctrl_row(ZVP_CTRL_ROW_FN_LONG,
                 ZVP_TR("Fn 键长按功能", "Fn Long Press", "Giữ phím Fn", "Fn 長押し機能", "กดปุ่ม Fn ค้าง", "Tahan Tombol Fn", "Fn 鍵長按功能"),
                 ZVP_TR("短按保持原厂 Fn，长按快速进工具", "Short Fn stays stock; long press opens quick tool", "Giữ Fn mở nhanh bộ lọc hoặc bảng màu", "長押しでフィルタ/パレットを開く", "กด Fn ค้างเปิดฟิลเตอร์หรือสี", "Tahan Fn untuk buka alat cepat", "長按 Fn 開啟快速工具"),
                 false, true, false);
#endif

    add_ctrl_row(ZVP_CTRL_ROW_SKIP_SQ,
                 ZVP_TR("模式键跳过 S&Q", "Mode Button Skip S&Q", "Bỏ qua S&Q", "S&Q モードをスキップ", "ข้ามโหมด S&Q", "Lewati Mode S&Q", "模式鍵跳過 S&Q"),
                 ZVP_TR("按机身顶部模式切换键时只在拍照↔录像切换", "Top Mode button cycles Still <-> Movie only", "Chuyển trực tiếp giữa Ảnh và Video", "静止画と動画のみを交互切替", "สลับเฉพาะภาพนิ่งและวิดีโอ", "Siklus langsung Foto <-> Video", "頂部模式鍵僅切換拍照與錄影"),
                 true, false, false);

#if ZVP_FEAT_LUT
    add_ctrl_row(ZVP_CTRL_ROW_EDGE_SWIPE,
                 ZVP_TR("左缘右滑抽屉 (滤镜)", "Left Edge Swipe -> LUT", "Vuốt trái -> LUT", "左端スワイプ -> LUT", "ปัดซ้าย -> ฟิลเตอร์", "Geser Kiri -> LUT", "左緣右滑抽屜 (濾鏡)"),
                 ZVP_TR("在取景屏幕左边缘向右滑动快速换 LUT", "Swipe right from left screen edge to open Filters", "Vuốt từ cạnh trái màn hình để chọn LUT", "画面左端からスワイプでLUT切替", "ปัดจากขอบซ้ายเพื่อเลือก LUT", "Usap tepi kiri untuk buka Filter LUT", "取景螢幕左緣右滑開啟 LUT 抽屜"),
                 true, false, false);
#endif

#if ZVP_FEAT_POSE_GUIDE
    add_ctrl_row(ZVP_CTRL_ROW_POSE_EDGE,
                 ZVP_TR("右缘左滑抽屉 (姿势)", "Right Edge Swipe -> Pose", "Vuốt phải -> Dáng", "右端スワイプ -> ポーズ", "ปัดขวา -> ท่าโพส", "Geser Kanan -> Pose", "右緣左滑抽屜 (姿勢)"),
                 ZVP_TR("在取景屏幕右边缘向左滑动选人像线稿", "Swipe left from right edge for Pose Guide", "Vuốt từ cạnh phải chọn dáng mẫu", "画面右端からスワイプでポーズ表示", "ปัดจากขอบขวาเพื่อเปิดท่าโพส", "Usap tepi kanan untuk Panduan Pose", "取景螢幕右緣左滑開啟姿勢線稿"),
                 true, false, false);
#endif

#if ZVP_FEAT_NATIVE_TOUCH
    add_ctrl_row(ZVP_CTRL_ROW_NATIVE_TOUCH,
                 ZVP_TR("Menu / Fn 触摸操作", "Menu / Fn Touch Control", "Cảm ứng Menu / Fn", "Menu / Fn タッチ対応", "สัมผัส Menu / Fn", "Sentuh Menu / Fn", "Menu / Fn 觸控操作"),
                 ZVP_TR("为索尼原厂菜单与 Fn 添加触控点击支持", "Enable touch control inside native Sony Menu & Fn", "Hỗ trợ chạm trên Menu & Fn gốc", "純正Menu/Fnでのタッチ操作を有効化", "รองรับการแตะในเมนู Sony และ Fn", "Aktifkan sentuhan di Menu & Fn Sony", "為原廠選單與 Fn 加入觸控支援"),
                 true, false, false);
#endif

    /* Subpage: Unified Action Picker Grid (640x397) */
#if ZVP_FEAT_ZOOM_LEVER
    s_ctrl.sub_picker = zvp_ui_make_panel(page, 0, 0, 640, 397, 0);
    lv_obj_set_style_border_width(s_ctrl.sub_picker, 0, 0);
    lv_obj_add_flag(s_ctrl.sub_picker, LV_OBJ_FLAG_HIDDEN);

    (void)zvp_ui_v2_subhead_create(
        s_ctrl.sub_picker,
        ZVP_TR("变焦拨杆功能", "Zoom Lever", "Cần zoom", "ズームレバー", "ก้านซูม", "Tuas Zoom", "變焦撥杆功能"),
        on_pk_back_clicked, NULL, &s_ctrl.btn_pk_back, &s_ctrl.lbl_pk_title);

    lv_obj_t *grid = lv_obj_create(s_ctrl.sub_picker);
    lv_obj_set_pos(grid, 0, 45);
    lv_obj_set_size(grid, 640, 304);
    lv_obj_set_style_bg_opa(grid, 0, 0);
    lv_obj_set_style_border_width(grid, 0, 0);
    lv_obj_set_style_radius(grid, 0, 0);
    lv_obj_set_style_pad_left(grid, 16, 0);
    lv_obj_set_style_pad_right(grid, 32, 0);
    lv_obj_set_style_pad_top(grid, 10, 0);
    lv_obj_set_style_pad_bottom(grid, 10, 0);
    lv_obj_set_style_pad_row(grid, 8, 0);
    lv_obj_set_style_pad_column(grid, 8, 0);
    lv_obj_set_flex_flow(grid, LV_FLEX_FLOW_ROW_WRAP);
    lv_obj_set_scroll_dir(grid, LV_DIR_VER);
    lv_obj_set_scrollbar_mode(grid, LV_SCROLLBAR_MODE_AUTO);
    lv_obj_set_style_width(grid, 6, LV_PART_SCROLLBAR);
    lv_obj_set_style_bg_color(grid, ZVP_COLOR_FOCUS_AMBER, LV_PART_SCROLLBAR);
    lv_obj_set_style_bg_opa(grid, 230, LV_PART_SCROLLBAR);
    lv_obj_set_style_radius(grid, 3, LV_PART_SCROLLBAR);
    lv_obj_set_style_pad_right(grid, 16, LV_PART_SCROLLBAR);

    static const zvp_zoom_func_t k_pk_display_order[] = {
        ZVP_ZOOM_FUNC_STOCK,
        ZVP_ZOOM_FUNC_FOCUS_FAR,
        ZVP_ZOOM_FUNC_FOCUS_NEAR,
        ZVP_ZOOM_FUNC_RACK_AB,
        ZVP_ZOOM_FUNC_EXP_FOCUS,
        ZVP_ZOOM_FUNC_WB,
        ZVP_ZOOM_FUNC_AEL,
        ZVP_ZOOM_FUNC_AWB_LOCK,
        ZVP_ZOOM_FUNC_AF_MF,
        ZVP_ZOOM_FUNC_PEAKING,
        ZVP_ZOOM_FUNC_ZEBRA,
        ZVP_ZOOM_FUNC_FALSE_COLOR,
        ZVP_ZOOM_FUNC_MODE_DIAL,
        ZVP_ZOOM_FUNC_DISABLE,
        ZVP_ZOOM_FUNC_SAFETY_SHUTTER,
        ZVP_ZOOM_FUNC_LUT_DRAWER,
        ZVP_ZOOM_FUNC_POSE_GUIDE,
        ZVP_ZOOM_FUNC_ISO,
        ZVP_ZOOM_FUNC_EXP_COMP,
        ZVP_ZOOM_FUNC_METERING,
        ZVP_ZOOM_FUNC_DRIVE_MODE,
        ZVP_ZOOM_FUNC_CREATIVE_STYLE,
        ZVP_ZOOM_FUNC_PICTURE_PROFILE,
        ZVP_ZOOM_FUNC_FOCUS_MODE,
        ZVP_ZOOM_FUNC_FOCUS_AREA,
        ZVP_ZOOM_FUNC_FACE_DETECT,
        ZVP_ZOOM_FUNC_SOFT_SKIN,
        ZVP_ZOOM_FUNC_PORTRAIT_FRAME,
        ZVP_ZOOM_FUNC_LOCK_ON_AF,
    };

    memset(s_ctrl.pk_grid_btns, 0, sizeof(s_ctrl.pk_grid_btns));
    s_ctrl.pk_order_cnt = 0;
    for (uint32_t k = 0u; k < (uint32_t)(sizeof(k_pk_display_order) / sizeof(k_pk_display_order[0])); ++k) {
        zvp_zoom_func_t fn = k_pk_display_order[k];
        if (!zoom_func_visible(fn)) continue;
        int idx = s_ctrl.pk_order_cnt++;
        lv_obj_t *zb = lv_button_create(grid);
        lv_obj_set_size(zb, 192, 54);
        zvp_ui_style_m1_row(zb);
        lv_obj_add_event_cb(zb, on_pk_item_clicked, LV_EVENT_CLICKED, (void *)(uintptr_t)fn);

        lv_obj_t *zl = zvp_ui_make_label(zb, zoom_func_ui_label(fn),
                                         &zvp_font_zh18, ZVP_COLOR_WHITE);
        lv_obj_set_width(zl, 180);
        lv_obj_set_style_text_align(zl, LV_TEXT_ALIGN_CENTER, 0);
        lv_label_set_long_mode(zl, LV_LABEL_LONG_CLIP);
        lv_obj_center(zl);

        s_ctrl.pk_grid_btns[idx] = zb;
        s_ctrl.pk_grid_lbls[idx] = zl;
        s_ctrl.pk_order[idx] = (uint8_t)fn;
    }

    s_ctrl.pk_status_box = zvp_ui_v2_make_sub_status(s_ctrl.sub_picker, &s_ctrl.pk_status_lbl);
#endif /* ZVP_FEAT_ZOOM_LEVER */
}

static void control_refresh(zvp_ui_t *ui, const zvp_runtime_t *rt)
{
    (void)ui;
    if (!rt || s_ctrl.row_cnt <= 0) return;

#if ZVP_FEAT_ZOOM_LEVER
    zvp_zoom_func_t wf = zoom_func_visible(rt->input.zoom_w_func)
                             ? rt->input.zoom_w_func : ZVP_ZOOM_FUNC_STOCK;
    zvp_zoom_func_t tf = zoom_func_visible(rt->input.zoom_t_func)
                             ? rt->input.zoom_t_func : ZVP_ZOOM_FUNC_STOCK;
#endif

    for (int i = 0; i < s_ctrl.row_cnt; ++i) {
        zvp_ui_v2_row_t *r = &s_ctrl.rows[i];
        switch (s_ctrl.row_kinds[i]) {
#if ZVP_FEAT_ZOOM_LEVER
        case ZVP_CTRL_ROW_ZOOM_W: {
            bool act = (wf != ZVP_ZOOM_FUNC_STOCK);
            zvp_ui_v2_row_set(r, act, false, zoom_func_ui_label(wf),
                              act ? ZVP_UI_TONE_GREEN : ZVP_UI_TONE_NEUTRAL, NULL);
            break;
        }
        case ZVP_CTRL_ROW_ZOOM_T: {
            bool act = (tf != ZVP_ZOOM_FUNC_STOCK);
            zvp_ui_v2_row_set(r, act, false, zoom_func_ui_label(tf),
                              act ? ZVP_UI_TONE_GREEN : ZVP_UI_TONE_NEUTRAL, NULL);
            break;
        }
        case ZVP_CTRL_ROW_MF_SPEED: {
            const char *spd = zoom_focus_speed_ui_label(rt->input.zoom_focus_speed);
            zvp_ui_v2_row_set(r, false, false, spd, ZVP_UI_TONE_AMBER, NULL);
            break;
        }
        case ZVP_CTRL_ROW_DIAL_DIR:
            zvp_ui_v2_row_set(r, false, false,
                              rt->input.dial_reverse
                                  ? ZVP_TR("W右/T左", "W-R/T-L", "W-P/T-T", "W右/T左", "Wขวา", "W-Kanan", "W右/T左")
                                  : ZVP_TR("W左/T右", "W-L/T-R", "W-T/T-P", "W左/T右", "Wซ้าย", "W-Kiri", "W左/T右"),
                              ZVP_UI_TONE_NEUTRAL, NULL);
            break;
        case ZVP_CTRL_ROW_DIAL_CENTER: {
            bool sup = zvp_bridge_center_replay_available();
            bool lock = !rt->input.dial_center_enabled && !sup;
            zvp_ui_v2_row_set(r, rt->input.dial_center_enabled, lock, NULL, ZVP_UI_TONE_GREEN,
                              lock ? ZVP_TR("当前相机配置下不可用", "Unavailable on this camera setup", "Không khả dụng", "利用不可", "ไม่พร้อมใช้งาน", "Tidak tersedia", "目前不可用")
                                   : ZVP_TR("无视变焦状态直接呼出虚拟模式拨盘", "Hold Center for P/A/S/M dial", "Giữ nút giữa chọn chế độ", "中央長押しで仮想ダイヤル", "กดกลางค้างเปิดวงแหวนโหมด", "Tahan tengah untuk dial mode", "長按中鍵開啟虛擬轉盤"));
            break;
        }
#endif
        case ZVP_CTRL_ROW_C1: {
            bool excl = (rt->input.c1_mode == ZVP_C1_MODE_SHORT_EXCLUSIVE);
            zvp_ui_v2_row_set(r, excl, false,
                              excl ? ZVP_TR("短按", "Short Tap", "Nhấn ngắn", "短押し", "กดสั้น", "Singkat", "短按")
                                   : ZVP_TR("长按 1s", "Hold 1s", "Giữ 1s", "1秒長押し", "กดค้าง 1 วิ", "Tahan 1d", "長按 1s"),
                              excl ? ZVP_UI_TONE_AMBER : ZVP_UI_TONE_NEUTRAL, NULL);
            break;
        }
#if ZVP_FEAT_PALETTE || ZVP_FEAT_LUT
        case ZVP_CTRL_ROW_FN_LONG: {
            const char *txt = ZVP_TR("关闭", "OFF", "Tắt", "切", "ปิด", "OFF", "關閉");
            zvp_ui_tone_t tone = ZVP_UI_TONE_NEUTRAL;
            bool act = false;
            if (rt->input.fn_long_mode == ZVP_FN_LONG_LUT) {
                txt = ZVP_TR("滤镜", "Filters", "Bộ lọc", "フィルタ", "ฟิลเตอร์", "Filter", "濾鏡");
                tone = ZVP_UI_TONE_GREEN;
                act = true;
            } else if (rt->input.fn_long_mode == ZVP_FN_LONG_PALETTE) {
                txt = ZVP_TR("调色盘", "Color Pad", "Bảng màu", "パレット", "พาเลตต์", "Palet", "調色盤");
                tone = ZVP_UI_TONE_GREEN;
                act = true;
            }
            zvp_ui_v2_row_set(r, act, false, txt, tone, NULL);
            break;
        }
#endif
        case ZVP_CTRL_ROW_SKIP_SQ:
            zvp_ui_v2_row_set(r, rt->input.skip_sq_enabled, false, NULL, ZVP_UI_TONE_GREEN, NULL);
            break;
#if ZVP_FEAT_LUT
        case ZVP_CTRL_ROW_EDGE_SWIPE:
            zvp_ui_v2_row_set(r, rt->input.edge_swipe_enabled, false, NULL, ZVP_UI_TONE_GREEN, NULL);
            break;
#endif
#if ZVP_FEAT_POSE_GUIDE
        case ZVP_CTRL_ROW_POSE_EDGE:
            zvp_ui_v2_row_set(r, rt->input.pose_edge_swipe_enabled, false, NULL, ZVP_UI_TONE_GREEN, NULL);
            break;
#endif
#if ZVP_FEAT_NATIVE_TOUCH
        case ZVP_CTRL_ROW_NATIVE_TOUCH: {
            zvp_menu_touch_stats_t mtf;
            zvp_menu_touch_get_stats(&mtf);
            char mtbuf[64];
            snprintf(mtbuf, sizeof(mtbuf),
                     rt->native_menu_touch_enabled
                         ? ZVP_TR("已激活 · 触摸 %u 次", "Active · %u hits", "Bật · %u lần", "有効 · %u 回", "ทำงาน · แตะ %u ครั้ง", "Aktif · %u ketuk", "已啟用 · 觸控 %u 次")
                         : ZVP_TR("恢复原厂无触控逻辑", "Stock non-touch menu", "Menu gốc", "純正非タッチ", "ใช้เมนูเดิมไม่แตะ", "Menu asli tanpa sentuh", "恢復原廠無觸控"),
                     (unsigned)mtf.events_handled);
            zvp_ui_v2_row_set(r, rt->native_menu_touch_enabled, false, NULL, ZVP_UI_TONE_GREEN, mtbuf);
            break;
        }
#endif
        default: break;
        }
    }

#if ZVP_FEAT_ZOOM_LEVER
    if (s_ctrl.submode == ZVP_CTRL_SUB_PICKER) {
        zvp_zoom_func_t cur_f = (s_ctrl.pk_target == 0u) ? wf : tf;
        for (int i = 0; i < s_ctrl.pk_order_cnt; ++i) {
            bool act = ((zvp_zoom_func_t)s_ctrl.pk_order[i] == cur_f);
            zvp_ui_v2_style_grid_btn(s_ctrl.pk_grid_btns[i], s_ctrl.pk_grid_lbls[i], act, false);
        }
        if (s_ctrl.pk_status_box && s_ctrl.pk_status_lbl) {
            char st[96];
            snprintf(st, sizeof(st),
                     ZVP_TR("当前选择: %s · MF 速度: %s",
                            "Selected: %s · MF Speed: %s",
                            "Đang chọn: %s · MF: %s",
                            "現在: %s · MF速度: %s",
                            "เลือก: %s · MF: %s",
                            "Dipilih: %s · Kec MF: %s",
                            "目前選擇: %s · MF 速度: %s"),
                     zoom_func_ui_label(cur_f),
                     zoom_focus_speed_ui_label(rt->input.zoom_focus_speed));
            zvp_ui_v2_set_sub_status(s_ctrl.pk_status_box, s_ctrl.pk_status_lbl, st, ZVP_UI_TONE_GREEN);
        }
    }
#endif
}

static lv_obj_t *control_initial_focus(void)
{
#if ZVP_FEAT_ZOOM_LEVER
    if (s_ctrl.submode == ZVP_CTRL_SUB_PICKER) {
        return (s_ctrl.pk_order_cnt > 0 && s_ctrl.pk_grid_btns[0])
                   ? s_ctrl.pk_grid_btns[0]
                   : s_ctrl.btn_pk_back;
    }
#endif
    if (s_ctrl.last_main_focus) return s_ctrl.last_main_focus;
    return (s_ctrl.row_cnt > 0) ? s_ctrl.rows[0].row : NULL;
}

static bool control_handle_modal_key(zvp_ui_t *ui, zvp_runtime_t *rt, uint32_t act_mask)
{
    (void)rt;
#if ZVP_FEAT_ZOOM_LEVER
    if (s_ctrl.submode == ZVP_CTRL_SUB_PICKER) {
        return zvp_ui_v2_grid_on_key(ui, s_ctrl.btn_pk_back,
                                     s_ctrl.pk_grid_btns, s_ctrl.pk_order_cnt, 3,
                                     act_mask, ctrl_exit_picker);
    }
#else
    (void)ui;
    (void)act_mask;
#endif
    return false;
}

static bool control_on_key(zvp_ui_t *ui, zvp_runtime_t *rt, uint32_t act_mask)
{
    (void)rt;
    if (s_ctrl.submode != ZVP_CTRL_SUB_HOME) return false;
    return zvp_ui_v2_list_on_key(ui, s_ctrl.rows, s_ctrl.row_cnt, act_mask);
}

static void control_on_leave(zvp_ui_t *ui, zvp_runtime_t *rt)
{
    (void)rt;
#if ZVP_FEAT_ZOOM_LEVER
    if (s_ctrl.submode != ZVP_CTRL_SUB_HOME) {
        ctrl_exit_picker(ui);
    }
#else
    (void)ui;
#endif
}

static void control_reset_state(void)
{
    s_ctrl.submode = ZVP_CTRL_SUB_HOME;
    s_ctrl.last_main_focus = (s_ctrl.row_cnt > 0) ? s_ctrl.rows[0].row : NULL;
}

const zvp_ui_page_ops_t g_zvp_ui_page_control = {
    .build             = control_build,
    .build_layers      = NULL,
    .refresh           = control_refresh,
    .sync_overlay      = NULL,
    .get_initial_focus = control_initial_focus,
    .on_key            = control_on_key,
    .handle_modal_key  = control_handle_modal_key,
    .on_leave          = control_on_leave,
    .reset_state       = control_reset_state,
};
