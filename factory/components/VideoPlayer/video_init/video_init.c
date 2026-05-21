#include "video_init.h"
#include <stdlib.h>
#include <string.h>

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/event_groups.h"
#include "esp_log.h"
#include "esp_err.h"
#include "esp_heap_caps.h"

#include "avi_player.h"       
#include "esp_jpeg_dec.h"     
#include "esp_lv_adapter.h"  
#include "lvgl.h"

#include <dirent.h>
#include <stdlib.h>
#include <string.h>

#define VIDEO_W   360
#define VIDEO_H   360


static esp_codec_dev_handle_t spk_codec_dev = NULL;

/* 事件组和事件位 */
static EventGroupHandle_t s_video_evt = NULL;

#define VIDEO_EVT_PLAY      (1 << 0)  
#define VIDEO_EVT_STOP      (1 << 1)

static const char *TAG = "video_player_dummy";

typedef struct {
    avi_player_handle_t avi_handle;

    const char **avi_file_list;
    int avi_file_count;
    TaskHandle_t play_task_handle;

    char current_file[256];   // 当前要播放的文件

    lv_display_t      *disp;
    jpeg_dec_handle_t  jpeg;
    uint16_t          *framebuf;
} video_player_t;

static video_player_t s_player;
static lv_obj_t * video_paly_bg = NULL;






esp_err_t video_player_play_path(const char *path)
{
    if (!path) {
        return ESP_ERR_INVALID_ARG;
    }
    if (!s_player.play_task_handle || !s_video_evt) {
        return ESP_ERR_INVALID_STATE;
    }

    /* 设置当前文件路径 */
    strncpy(s_player.current_file, path, sizeof(s_player.current_file) - 1);
    s_player.current_file[sizeof(s_player.current_file) - 1] = '\0';

    /* 发送 PLAY 事件 */
    xEventGroupSetBits(s_video_evt, VIDEO_EVT_PLAY);
    return ESP_OK;
}

void video_player_stop(void)
{
    avi_player_play_stop(s_player.avi_handle);
}


static esp_err_t video_dummy_init(video_player_t *vp)
{
    size_t buf_size = VIDEO_W * VIDEO_H * sizeof(uint16_t);

    // 用 JPEG 提供的对齐分配函数，保证 16 字节对齐
    vp->framebuf = (uint16_t *)jpeg_calloc_align(buf_size, 16);
    if (!vp->framebuf) {
        ESP_LOGE(TAG, "no mem for framebuf");
        return ESP_ERR_NO_MEM;
    }

    jpeg_dec_config_t cfg = DEFAULT_JPEG_DEC_CONFIG();
    cfg.output_type = JPEG_PIXEL_FORMAT_RGB565_BE;

    jpeg_error_t jerr = jpeg_dec_open(&cfg, &vp->jpeg);
    if (jerr != JPEG_ERR_OK) {
        ESP_LOGE(TAG, "jpeg_dec_open failed");
        jpeg_free_align(vp->framebuf);
        vp->framebuf = NULL;
        return ESP_FAIL;
    }

    return ESP_OK;
}

static void video_dummy_deinit(video_player_t *vp)
{
    if (vp->jpeg) {
        jpeg_dec_close(vp->jpeg);
        vp->jpeg = NULL;
    }
    if (vp->framebuf) {
        jpeg_free_align(vp->framebuf);
        vp->framebuf = NULL;
    }
}

static void video_dummy_draw_frame(video_player_t *vp, frame_data_t *data)
{
    if (!vp || !vp->disp || !vp->jpeg || !vp->framebuf) {
        return;
    }
    if (!data || !data->data || data->data_bytes == 0) {
        return;
    }

    jpeg_dec_io_t io = {
        .inbuf     = data->data,
        .inbuf_len = (int)data->data_bytes,
        .outbuf    = (uint8_t *)vp->framebuf,
    };

    jpeg_dec_header_info_t info;
    if (jpeg_dec_parse_header(vp->jpeg, &io, &info) != JPEG_ERR_OK) {
        ESP_LOGW(TAG, "jpeg_dec_parse_header failed");
        return;
    }

    int outbuf_len = 0;
    jpeg_dec_get_outbuf_len(vp->jpeg, &outbuf_len);
    if (outbuf_len > (int)(VIDEO_W * VIDEO_H * sizeof(uint16_t))) {
        ESP_LOGW(TAG, "outbuf too small");
        return;
    }

    if (jpeg_dec_process(vp->jpeg, &io) != JPEG_ERR_OK) {
        ESP_LOGW(TAG, "jpeg_dec_process failed");
        return;
    }
    int x_s,y_s;
    x_s = (VIDEO_W-info.width)/2;
    y_s = (VIDEO_H-info.height)/2;
    esp_err_t err = esp_lv_adapter_dummy_draw_blit(
        vp->disp,
        x_s, y_s,
        x_s+info.width, y_s+info.height,
        vp->framebuf,
        true
    );
    (void)err;

    
}


static void video_cb(frame_data_t *data, void *arg)
{
    video_player_t *vp = (video_player_t *)arg;
    video_dummy_draw_frame(vp, data);
}

static void audio_cb(frame_data_t *data, void *arg)
{
    if (data == NULL || data->data == NULL || data->data_bytes == 0) {
        return;
    }
    esp_err_t ret = esp_codec_dev_write(spk_codec_dev, data->data, data->data_bytes);
    if (ret != ESP_OK) {
        ESP_LOGW("AVI_AUDIO", "write failed: %s, bytes=%d", esp_err_to_name(ret), data->data_bytes);
    }
}

static void user_audio_set_clock_cb(uint32_t rate, uint32_t bits_cfg, uint32_t ch, void *arg)
{
    ESP_LOGI("AVI_AUDIO", "set clock: rate=%lu, bits=%lu, ch=%lu", rate, bits_cfg, ch);
    esp_codec_dev_sample_info_t fs = {
        .sample_rate     = rate,
        .channel         = ch,
        .bits_per_sample = bits_cfg,
    };
    esp_codec_dev_close(spk_codec_dev);
    esp_err_t ret = esp_codec_dev_open(spk_codec_dev, &fs);
    ESP_LOGI("AVI_AUDIO", "codec open: %s", esp_err_to_name(ret));
}

static void avi_play_done_cb(void *arg)
{
    video_player_t *vp = (video_player_t *)arg;
    esp_lv_adapter_set_dummy_draw(vp->disp, false);
    bsp_display_lock(-1);
    lv_obj_add_flag(video_paly_bg, LV_OBJ_FLAG_HIDDEN);
    bsp_display_unlock();
    xEventGroupSetBits(s_video_evt, VIDEO_EVT_STOP);
}

static void video_player_task(void *arg)
{
    video_player_t *vp = (video_player_t *)arg;

    avi_player_config_t cfg = {
        .buffer_size        = 1024 * 1024,
        .video_cb           = video_cb,
        .audio_cb           = audio_cb,
        .audio_set_clock_cb = user_audio_set_clock_cb,
        .avi_play_end_cb    = avi_play_done_cb,
        .priority           = 10,
        .coreID             = 0,
        .user_data          = vp,
        .stack_size         = 12 * 1024,
        .stack_in_psram     = true,
    };

    if (avi_player_init(cfg, &vp->avi_handle) != ESP_OK) {
        ESP_LOGE(TAG, "avi_player_init failed");
        vTaskDelete(NULL);
    }

    if (video_dummy_init(vp) != ESP_OK) {
        avi_player_deinit(vp->avi_handle);
        vTaskDelete(NULL);
    }


    while (1) 
    {
        /* 阻塞等待任意一个事件：PLAY / PAUSE / RESUME / STOP */
        EventBits_t bits = xEventGroupWaitBits(
            s_video_evt,
            VIDEO_EVT_PLAY  | VIDEO_EVT_STOP,
            pdTRUE,      
            pdFALSE,    
            portMAX_DELAY
        );

        if (bits & VIDEO_EVT_STOP) {

            if (vp->avi_handle) {
                esp_err_t ret =  esp_lv_adapter_set_dummy_draw(vp->disp, false);
            }
        }

        if (bits & VIDEO_EVT_PLAY) {
            if (vp->current_file[0] == '\0') {
                ESP_LOGE(TAG, "PLAY event but no file set");
                continue;
            }
            ESP_LOGI(TAG, "Play AVI: %s", vp->current_file);
            esp_lv_adapter_set_dummy_draw(vp->disp, true);
            vTaskDelay(pdMS_TO_TICKS(10));
            avi_player_play_from_file(vp->avi_handle, vp->current_file);
        }
    }

    esp_lv_adapter_set_dummy_draw(vp->disp, false);
    avi_player_play_stop(vp->avi_handle);
    avi_player_deinit(vp->avi_handle);
    video_dummy_deinit(vp);

    vTaskDelete(NULL);
}

void video_player_start(lv_display_t *disp,const char **file_list,int file_count)
{
    memset(&s_player, 0, sizeof(s_player));
    s_player.disp            = disp;
    s_player.avi_file_list   = file_list;
    s_player.avi_file_count  = file_count;
    s_player.current_file[0] = '\0';

    if (s_video_evt == NULL) {
        s_video_evt = xEventGroupCreate();   
    }

    spk_codec_dev = bsp_audio_codec_speaker_init();
    
    xTaskCreatePinnedToCore(
        video_player_task,
        "video_player_task",
        6 * 1024,
        &s_player,
        4,
        &s_player.play_task_handle,
        0
    );
}






// 全局样式对象声明
static lv_style_t style_list;
static lv_style_t style_list_btn;
static lv_style_t style_list_text;
static lv_style_t style_list_btn_pressed;
static lv_style_t style_list_btn_hover;
static lv_style_t style_back_btn;        // 返回按钮样式
static lv_style_t style_back_btn_pressed;// 返回按钮按下样式

static lv_obj_t *wifi_screen = NULL;
static lv_obj_t *list1 = NULL;

static void event_handler(lv_event_t * e)
{
    lv_event_code_t code = lv_event_get_code(e);
    lv_obj_t * obj = lv_event_get_target(e);
    if(code == LV_EVENT_CLICKED) {
        lv_obj_remove_flag(video_paly_bg, LV_OBJ_FLAG_HIDDEN);
        esp_lv_adapter_refresh_now(s_player.disp);
        LV_UNUSED(obj);
        ESP_LOGI(TAG,"VIDEO PATH: %s", lv_list_get_button_text(list1, obj));
        video_player_play_path(lv_list_get_button_text(list1, obj));
    }
}

static void stop_event_handler(lv_event_t * e)
{
    lv_event_code_t code = lv_event_get_code(e);

    if(code == LV_EVENT_CLICKED) {
        lv_obj_add_flag(video_paly_bg, LV_OBJ_FLAG_HIDDEN);
        video_player_stop();
        ESP_LOGI(TAG,"stop play video");
    }
}

void init_video_ui_screen(lv_obj_t *parent,generic_file_list_t *file_list)
{
    
    // ===================== 初始化样式对象（LVGL 8.x兼容） =====================
    lv_style_init(&style_list);
    lv_style_init(&style_list_btn);
    lv_style_init(&style_list_text);
    lv_style_init(&style_list_btn_pressed);
    lv_style_init(&style_list_btn_hover);
    lv_style_init(&style_back_btn);
    lv_style_init(&style_back_btn_pressed);

    // ===================== 列表容器样式（浅色主容器） =====================
    lv_style_set_pad_all(&style_list, 8);          
    lv_style_set_pad_row(&style_list, 4);          
    lv_style_set_border_width(&style_list, 0);
    lv_style_set_radius(&style_list, 12);          
    lv_style_set_bg_color(&style_list, lv_color_hex(0xF8F9FA));  
    lv_style_set_bg_opa(&style_list, LV_OPA_COVER);
    lv_style_set_shadow_width(&style_list, 2);     
    lv_style_set_shadow_color(&style_list, lv_color_hex(0x000000));
    lv_style_set_shadow_opa(&style_list, LV_OPA_10);
    lv_style_set_shadow_offset_y(&style_list, 2);

    // ===================== 列表按钮默认样式（白底按钮） =====================
    lv_style_set_height(&style_list_btn, 45);      
    lv_style_set_pad_left(&style_list_btn, 10);    
    lv_style_set_pad_right(&style_list_btn, 10);   
    lv_style_set_border_width(&style_list_btn, 0);
    lv_style_set_radius(&style_list_btn, 8);       
    lv_style_set_bg_color(&style_list_btn, lv_color_hex(0xFFFFFF));  
    lv_style_set_text_font(&style_list_btn, &lv_font_montserrat_22);
    lv_style_set_text_color(&style_list_btn, lv_color_hex(0x333333));  
    // 底部分隔线样式
    lv_style_set_border_width(&style_list_btn, 1);
    lv_style_set_border_side(&style_list_btn, LV_BORDER_SIDE_BOTTOM);
    lv_style_set_border_color(&style_list_btn, lv_color_hex(0xE5E7EB));  

    // ===================== 分类文本样式（浅灰标题） =====================
    lv_style_set_text_font(&style_list_text, &lv_font_montserrat_22);
    lv_style_set_text_color(&style_list_text, lv_color_hex(0x6C757D));  
    lv_style_set_bg_color(&style_list_text, lv_color_hex(0xF8F9FA));    
    lv_style_set_bg_opa(&style_list_text, LV_OPA_COVER);
    lv_style_set_pad_all(&style_list_text, 10);
    lv_style_set_pad_bottom(&style_list_text, 5);

    // ===================== 按钮按下样式（淡蓝反馈） =====================
    lv_style_set_bg_color(&style_list_btn_pressed, lv_color_hex(0xEFF6FF));  
    lv_style_set_text_color(&style_list_btn_pressed, lv_color_hex(0x0D6EFD));  
    lv_style_set_border_color(&style_list_btn_pressed, lv_color_hex(0xE5E7EB));  

    // ===================== 按钮悬浮样式（轻微高亮） =====================
    lv_style_set_bg_color(&style_list_btn_hover, lv_color_hex(0xF9FBFF));  
    lv_style_set_text_color(&style_list_btn_hover, lv_color_hex(0x333333));

    // ===================== 返回按钮样式 =====================
    lv_style_set_size(&style_back_btn, 40, 40);                // 圆形按钮尺寸
    lv_style_set_radius(&style_back_btn, 20);                  // 圆形圆角
    lv_style_set_bg_color(&style_back_btn, lv_color_hex(0xFFFFFF));  // 白色背景
    lv_style_set_border_width(&style_back_btn, 0);
    lv_style_set_shadow_width(&style_back_btn, 2);             // 轻微阴影
    lv_style_set_shadow_color(&style_back_btn, lv_color_hex(0x000000));
    lv_style_set_shadow_opa(&style_back_btn, LV_OPA_10);
    lv_style_set_shadow_offset_y(&style_back_btn, 2);
    lv_style_set_text_font(&style_back_btn, &lv_font_montserrat_18);  // 图标字体
    lv_style_set_text_color(&style_back_btn, lv_color_hex(0x333333));  // 深灰图标
    lv_style_set_align(&style_back_btn, LV_ALIGN_CENTER);       // 图标居中

    // ===================== 返回按钮按下样式 =====================
    lv_style_set_bg_color(&style_back_btn_pressed, lv_color_hex(0xEFF6FF));  // 淡蓝背景
    lv_style_set_text_color(&style_back_btn_pressed, lv_color_hex(0x0D6EFD));  // 蓝色图标

    // ===================== 屏幕背景样式 =====================
    lv_obj_set_style_bg_color(parent, lv_color_hex(0x000000), LV_PART_MAIN);  
    lv_obj_set_style_bg_opa(parent, LV_OPA_COVER, LV_PART_MAIN);

    // ===================== 创建主屏幕容器（核心：禁止滚动） =====================

    wifi_screen = lv_obj_create(parent);
    lv_obj_set_size(wifi_screen, 360, 280);
    lv_obj_set_style_bg_color(wifi_screen, lv_color_hex(0xFAFAFA), LV_PART_MAIN);
    lv_obj_set_style_bg_opa(wifi_screen, LV_OPA_COVER, LV_PART_MAIN);
    lv_obj_set_style_border_width(wifi_screen, 0, LV_PART_MAIN);
    lv_obj_set_style_radius(wifi_screen, 16, LV_PART_MAIN);
    lv_obj_set_style_shadow_width(wifi_screen, 4, LV_PART_MAIN);
    lv_obj_set_style_shadow_color(wifi_screen, lv_color_hex(0x000000), LV_PART_MAIN);
    lv_obj_set_style_shadow_opa(wifi_screen, LV_OPA_10, LV_PART_MAIN);
    lv_obj_set_style_shadow_offset_y(wifi_screen, 4, LV_PART_MAIN);
    lv_obj_center(wifi_screen);
    lv_obj_set_scrollbar_mode(wifi_screen, LV_SCROLLBAR_MODE_OFF);
    lv_obj_remove_flag(wifi_screen, LV_OBJ_FLAG_SCROLLABLE);

    lv_obj_t *title_label = lv_label_create(wifi_screen);
    lv_label_set_text(title_label, "video");  
    lv_obj_set_style_text_color(title_label, lv_color_black(), 0);
    lv_obj_set_style_text_font(title_label, &lv_font_montserrat_22, 0);
    lv_obj_align(title_label, LV_ALIGN_TOP_MID, 0, 10);

    // ===================== 创建列表容器 =====================
    list1 = lv_list_create(wifi_screen);
    lv_obj_add_style(list1, &style_list, LV_PART_MAIN);
    lv_obj_set_size(list1, 360, 220);  
    lv_obj_align(list1,LV_ALIGN_CENTER,0,30);
    lv_obj_set_style_pad_top(list1, 0, LV_PART_MAIN);
    lv_obj_set_style_pad_bottom(list1, 0, LV_PART_MAIN);

    // ===================== 添加分类和文本 =====================
    ESP_LOGI(TAG,"file_list->count=%d",file_list->count);
    for (size_t i = 0; i < file_list->count; i++)
    {
        lv_obj_t *file_name = lv_list_add_button(list1, LV_SYMBOL_LIST, file_list->list[i]);
        lv_obj_add_style(file_name, &style_list_btn, LV_PART_MAIN);
        lv_obj_add_event_cb(file_name, event_handler, LV_EVENT_CLICKED, NULL);
    }

    video_paly_bg = lv_button_create(lv_screen_active());
    lv_obj_set_size(video_paly_bg, 360, 360);
    lv_obj_set_style_bg_color(video_paly_bg, lv_color_hex(0x000000), LV_STATE_DEFAULT); 
    lv_obj_add_event_cb(video_paly_bg, stop_event_handler, LV_EVENT_ALL, NULL);
    lv_obj_align(video_paly_bg, LV_ALIGN_CENTER, 0, 0);
    lv_obj_add_flag(video_paly_bg, LV_OBJ_FLAG_HIDDEN);
}
