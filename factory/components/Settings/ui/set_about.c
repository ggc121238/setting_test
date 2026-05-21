#include "set_about.h"

#include "esp_system.h"
#include "esp_wifi.h"
#include "esp_idf_version.h"
#include "set_lv_style.h"

static lv_obj_t *return_screen = NULL;
static lv_obj_t *about_screen = NULL;
static lv_obj_t *back_btn = NULL;
static lv_obj_t *scroll_container = NULL;  // 滚动容器

static void back_btn_click_event_cb(lv_event_t *e);
static char *get_mac_address(void);
static void init_about_lv_style(void);

static lv_style_t style_about_title;    // 标题样式
static lv_style_t style_about_label;    // 左侧标签样式
static lv_style_t style_about_value;    // 右侧值样式
static lv_style_t style_about_row;      // 行容器样式

/**
 * @brief 初始化关于页面（优化版 360×360）
 */
void init_about_settings_screen(lv_obj_t *parent, lv_obj_t *ret_scr)
{
    return_screen = ret_scr;

    // 屏幕背景 360×360
    lv_obj_set_style_bg_color(parent, lv_color_hex(0x000000), LV_PART_MAIN);
    lv_obj_set_style_bg_opa(parent, LV_OPA_COVER, LV_PART_MAIN);

    set_screen_styles_t *styles = get_set_screen_styles();
    init_about_lv_style();

    // ===================== 主卡片容器 =====================
    about_screen = lv_obj_create(parent);
    lv_obj_set_size(about_screen, 360, 320);
    lv_obj_align(about_screen, LV_ALIGN_BOTTOM_MID, 0, 0);
    lv_obj_set_style_bg_color(about_screen, lv_color_hex(0xFAFAFA), LV_PART_MAIN);
    lv_obj_set_style_bg_opa(about_screen, LV_OPA_COVER, LV_PART_MAIN);
    lv_obj_set_style_border_width(about_screen, 0, LV_PART_MAIN);
    lv_obj_set_style_radius(about_screen, 16, LV_PART_MAIN);
    lv_obj_set_style_shadow_width(about_screen, 4, LV_PART_MAIN);
    lv_obj_set_style_shadow_color(about_screen, lv_color_hex(0x000000), LV_PART_MAIN);
    lv_obj_set_style_shadow_opa(about_screen, LV_OPA_10, LV_PART_MAIN);
    lv_obj_set_style_shadow_offset_y(about_screen, 4, LV_PART_MAIN);
    lv_obj_set_scrollbar_mode(about_screen, LV_SCROLLBAR_MODE_OFF);
    lv_obj_remove_flag(about_screen, LV_OBJ_FLAG_SCROLLABLE);

    // ===================== 返回按钮（顶部40px下方） =====================
    back_btn = lv_button_create(about_screen);
    lv_obj_add_style(back_btn, &styles->back_btn, LV_PART_MAIN);
    lv_obj_add_style(back_btn, &styles->back_btn_pressed, LV_STATE_PRESSED);
    lv_obj_align(back_btn, LV_ALIGN_TOP_LEFT, 24, 0);  // 顶部留白40px
    lv_obj_add_event_cb(back_btn, back_btn_click_event_cb, LV_EVENT_CLICKED, NULL);

    lv_obj_t *back_icon = lv_label_create(back_btn);
    lv_label_set_text(back_icon, LV_SYMBOL_LEFT);
    lv_obj_center(back_icon);

    // ===================== 标题 =====================
    lv_obj_t *title_label = lv_label_create(about_screen);
    lv_label_set_text(title_label, "Device information");
    lv_obj_add_style(title_label, &style_about_title, 0);
    lv_obj_align(title_label, LV_ALIGN_TOP_MID, 0, 48);

    // ===================== 滚动容器（内容超长可滚动） =====================
    scroll_container = lv_obj_create(about_screen);
    lv_obj_set_size(scroll_container, 340, 260);
    lv_obj_align(scroll_container, LV_ALIGN_BOTTOM_MID, 0, 10);
    lv_obj_set_flex_flow(scroll_container, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_ver(scroll_container, 10, 0);
    lv_obj_set_style_pad_hor(scroll_container, 10, 0);
    lv_obj_set_style_pad_row(scroll_container, 2, 0);
    lv_obj_set_style_bg_opa(scroll_container, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(scroll_container, 0, 0);

    // 开启滚动
    lv_obj_set_scrollbar_mode(scroll_container, LV_SCROLLBAR_MODE_ACTIVE);
    lv_obj_add_flag(scroll_container, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_clear_flag(scroll_container, LV_OBJ_FLAG_SCROLL_ELASTIC);

    // ===================== 行创建宏（自动布局+分隔线） =====================
    #define CREATE_ABOUT_ROW(container, label_text, value_text) do { \
        lv_obj_t *row = lv_obj_create(container); \
        lv_obj_add_style(row, &style_about_row, 0); \
        lv_obj_set_size(row, lv_pct(100), LV_SIZE_CONTENT); \
        lv_obj_set_flex_flow(row, LV_FLEX_FLOW_ROW); \
        lv_obj_set_flex_align(row, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER); \
        lv_obj_set_style_pad_ver(row, 14, 0); \
        lv_obj_set_style_pad_hor(row, 8, 0); \
        lv_obj_set_style_border_width(row, 1, 0); \
        lv_obj_set_style_border_side(row, LV_BORDER_SIDE_BOTTOM, 0); \
        lv_obj_set_style_border_color(row, lv_color_hex(0xEAECEF), 0); \
        \
        lv_obj_t *lbl = lv_label_create(row); \
        lv_label_set_text(lbl, label_text); \
        lv_obj_add_style(lbl, &style_about_label, 0); \
        \
        lv_obj_t *val = lv_label_create(row); \
        lv_label_set_text(val, value_text); \
        lv_obj_add_style(val, &style_about_value, 0); \
    } while(0)

    // ===================== 创建信息项 =====================
    CREATE_ABOUT_ROW(scroll_container, "Driver:", "ESP32-S3-Touch-LCD-1.85B");
    CREATE_ABOUT_ROW(scroll_container, "fw version:", "V1.0.0");
    CREATE_ABOUT_ROW(scroll_container, "MAC:", get_mac_address());
    CREATE_ABOUT_ROW(scroll_container, "SDK:", "ESP_IDF_5.5.3");
}

static void init_about_lv_style(void)
{
    // 标题
    lv_style_init(&style_about_title);
    lv_style_set_text_font(&style_about_title, &lv_font_montserrat_24);
    lv_style_set_text_color(&style_about_title, lv_color_hex(0x222222));
    lv_style_set_text_align(&style_about_title, LV_TEXT_ALIGN_CENTER);

    // 左侧标签
    lv_style_init(&style_about_label);
    lv_style_set_text_font(&style_about_label, &lv_font_montserrat_18);
    lv_style_set_text_color(&style_about_label, lv_color_hex(0x555555));

    // 右侧数值
    lv_style_init(&style_about_value);
    lv_style_set_text_font(&style_about_value, &lv_font_montserrat_18);
    lv_style_set_text_color(&style_about_value, lv_color_hex(0x111111));
    lv_style_set_text_align(&style_about_value, LV_TEXT_ALIGN_RIGHT);

    // 行容器
    lv_style_init(&style_about_row);
    lv_style_set_bg_opa(&style_about_row, LV_OPA_TRANSP);
    lv_style_set_border_width(&style_about_row, 0);
}

static void back_btn_click_event_cb(lv_event_t *e)
{
    lv_event_code_t code = lv_event_get_code(e);
    if (code == LV_EVENT_CLICKED) {
        if (return_screen) {
            lv_scr_load(return_screen);
        }
    }
}

static char *get_mac_address(void)
{
    static char mac_str[18] = {0};
    uint8_t mac_addr[6] = {0};
    esp_wifi_get_mac(WIFI_IF_STA, mac_addr);
    snprintf(mac_str, sizeof(mac_str), "%02X:%02X:%02X:%02X:%02X:%02X",
             mac_addr[0], mac_addr[1], mac_addr[2],
             mac_addr[3], mac_addr[4], mac_addr[5]);
    return mac_str;
}