#include <stdio.h>
#include <string.h>
#include <errno.h>
#include "esp_log.h"
#include "esp_heap_caps.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/semphr.h"
#include "record_demo.h"
#include "bsp_board_extra.h"

static const char *TAG = "AUDIO_RECORD";

#define BUFFER_SIZE     (1024)
#define SAMPLE_RATE     (24000)

// 标准 WAV 文件头结构 (44 字节)
typedef struct __attribute__((packed)) {
    char riff[4];           // "RIFF"
    uint32_t fileSize;      // 总文件大小 - 8
    char wave[4];           // "WAVE"
    char fmt[4];            // "fmt "
    uint32_t fmtSize;       // 16
    uint16_t format;        // 1 (PCM)
    uint16_t channels;      // 声道数
    uint32_t sampleRate;    // 采样率
    uint32_t byteRate;      // 码率
    uint16_t blockAlign;    // 块对齐
    uint16_t bitsPerSample; // 位深
    char data[4];           // "data"
    uint32_t dataSize;      // 纯音频数据大小
} wav_header_t;

// 生命周期管理全局变量
static SemaphoreHandle_t g_record_sem = NULL;
static volatile bool g_is_recording = false;
static volatile bool g_task_run = false;
static TaskHandle_t g_record_task_handle = NULL;
static esp_codec_dev_handle_t g_mic_codec_dev = NULL;

static record_event_cb_t g_record_cb = NULL;
static void *g_record_user_data = NULL;

static void dispatch_record_event(record_event_t event);
static void record_ui_init(void);

/**
 * @brief 内部录音常驻任务
 */
static void audio_record_task(void *arg) {
    int16_t *recording_buffer = (int16_t *)heap_caps_malloc(BUFFER_SIZE, MALLOC_CAP_DEFAULT);
    if (!recording_buffer) {
        ESP_LOGE(TAG, "Failed to allocate recording buffer");
        vTaskDelete(NULL);
        return;
    }

    while (g_task_run) {
        // 阻塞等待 Start 信号量
        if (xSemaphoreTake(g_record_sem, portMAX_DELAY) == pdTRUE && g_task_run) {
            FILE *record_file = fopen("/sdcard/recording.wav", "wb");
            if (!record_file) {
                ESP_LOGE(TAG, "Failed to open file! errno: %d", errno);
                g_is_recording = false;
                continue;
            }

            // 1. 配置并打开麦克风流
            esp_codec_dev_sample_info_t fs = {
                .bits_per_sample = 16,
                .channel = 2,
                .sample_rate = SAMPLE_RATE,
            };
            esp_codec_dev_set_in_gain(g_mic_codec_dev, 42.0);
            esp_codec_dev_open(g_mic_codec_dev, &fs);

            // 2. 写入初始占位文件头
            wav_header_t header = {0};
            fwrite(&header, sizeof(wav_header_t), 1, record_file);
            setvbuf(record_file, NULL, _IOFBF, BUFFER_SIZE);

            size_t total_data_bytes = 0;
            ESP_LOGI(TAG, "Recording started...");

            // 3. 循环采集数据并写入文件
            while (g_is_recording) {
                if (esp_codec_dev_read(g_mic_codec_dev, recording_buffer, BUFFER_SIZE) == ESP_OK) {
                    total_data_bytes += fwrite(recording_buffer, 1, BUFFER_SIZE, record_file);
                }
            }

            // 4. 录音结束，更新文件头信息以确保播放器兼容性
            header = (wav_header_t){
                .riff = {'R','I','F','F'},
                .fileSize = 36 + total_data_bytes,
                .wave = {'W','A','V','E'},
                .fmt = {'f','m','t',' '},
                .fmtSize = 16,
                .format = 1,
                .channels = 2,
                .sampleRate = SAMPLE_RATE,
                .byteRate = SAMPLE_RATE * 2 * (16 / 8),
                .blockAlign = 2 * (16 / 8),
                .bitsPerSample = 16,
                .data = {'d','a','t','a'},
                .dataSize = total_data_bytes
            };
            fseek(record_file, 0, SEEK_SET);
            fwrite(&header, sizeof(wav_header_t), 1, record_file);

            // 5. 关闭文件与设备流
            fclose(record_file);
            //esp_codec_dev_close(g_mic_codec_dev);
            ESP_LOGI(TAG, "Recording stopped. Saved %d bytes to SD card.", total_data_bytes);
            dispatch_record_event(RECORD_EVENT_STOP); // 在这里触发，确保文件已安全保存
        }
    }

    if (g_record_sem) {
        xSemaphoreGive(g_record_sem); // 强行解除任务阻塞以使其退出
        vSemaphoreDelete(g_record_sem);
        g_record_sem = NULL;
    }
    free(recording_buffer);
    vTaskDelete(NULL);
}

/**
 * @brief 初始化录音资源 (程序启动时调用一次)
 */
void audio_record_init(esp_codec_dev_handle_t dev) 
{
    if (g_record_sem == NULL) {
        g_record_sem = xSemaphoreCreateBinary();
        g_mic_codec_dev = dev;
        g_task_run = true;
        xTaskCreate(audio_record_task, "audio_record_task", 4096, NULL, 5, &g_record_task_handle);
        ESP_LOGI(TAG, "Recording system initialized.");
    }
    record_ui_init();
}

/**
 * @brief 开始录音 (按钮按下时长按调用)
 */
void audio_record_start(void) {
    if (g_task_run && !g_is_recording) {
        g_is_recording = true;
        xSemaphoreGive(g_record_sem); // 唤醒常驻任务
    }
}

/**
 * @brief 停止录音 (按钮释放时调用)
 */
void audio_record_stop(void) {
    if (g_is_recording) {
        g_is_recording = false; // 任务内部检测到标志位后会自动执行收尾
    }
}

/**
 * @brief 彻底释放资源 (可选)
 */
void audio_record_deinit(void) 
{
    g_task_run = false;
    g_is_recording = false;
    g_mic_codec_dev = false;
    ESP_LOGI(TAG, "Recording system deinitialized.");
}

/**
 * @brief 注册录音事件回调函数
 */
void audio_record_register_callback(record_event_cb_t cb, void *user_data) 
{
    g_record_cb = cb;
    g_record_user_data = user_data;
}

/**
 * @brief 内部调用函数：用于触发已注册的回调
 */
static void dispatch_record_event(record_event_t event) 
{
    if (g_record_cb) {
        g_record_cb(event, g_record_user_data);
    }
}


static lv_obj_t * label_btn;

static void event_handler(lv_event_t * e)
{
    lv_event_code_t code = lv_event_get_code(e);
    lv_obj_t * obj = (lv_obj_t * )lv_event_get_target(e);

    if(code == LV_EVENT_VALUE_CHANGED) {
        uint8_t is_on = lv_obj_has_state(obj, LV_STATE_CHECKED) ? 1 : 0;
        if(is_on == 1)
        {
            Audio_Stop_Play();
            audio_record_start();
            lv_label_set_text(label_btn, "Recording");
        }
        else 
        {
            audio_record_stop();
            lv_label_set_text(label_btn, "REC start");
        }
        
    }
}

void my_record_handler(record_event_t event, void *user_data) {
    if (event == RECORD_EVENT_START) {
        printf("UI 提示：正在录音...\n");
    } else if (event == RECORD_EVENT_STOP) {
        printf("UI 提示：录音结束。\n");
        Audio_Play_Music("file://sdcard/recording.wav");
    }
}


static void record_ui_init(void)
{
    /* 创建一个容器来垂直排列参数、路径和按钮 */
    lv_obj_t * cont = lv_obj_create(lv_screen_active());
    lv_obj_set_size(cont, lv_pct(100), lv_pct(100));
    lv_obj_set_flex_flow(cont, LV_FLEX_FLOW_COLUMN); 
    lv_obj_set_flex_align(cont, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_gap(cont, 8, 0); 

    /* --- 音频参数展示 --- */
    lv_obj_t * label_sr = lv_label_create(cont);
    lv_label_set_text_fmt(label_sr, "Sample Rate: %d Hz", 24000);

    lv_obj_t * label_ch = lv_label_create(cont);
    lv_label_set_text(label_ch, "Channels: 2 (Stereo)");

    lv_obj_t * label_bit = lv_label_create(cont);
    lv_label_set_text(label_bit, "Bit Width: 16 bit");

    /* --- 文件名路径展示 --- */
    lv_obj_t * label_path = lv_label_create(cont);
    // 设置路径，建议使用您代码中定义的 "/sdcard/recording.wav"
    lv_label_set_text(label_path, "Path: /sdcard/recording.wav");
    lv_obj_set_style_text_color(label_path, lv_palette_main(LV_PALETTE_BLUE), 0);
    lv_obj_set_style_text_font(label_path, &lv_font_montserrat_14, 0);
    lv_label_set_long_mode(label_path, LV_LABEL_LONG_SCROLL_CIRCULAR);  // 循环滚动
    lv_label_set_long_mode(label_path, LV_LABEL_LONG_SCROLL_CIRCULAR); // 如果路径过长则循环滚动
    lv_obj_set_width(label_path, 200); // 限制宽度以便触发滚动

    /* --- 录音控制按钮 --- */
    lv_obj_t * btn2 = lv_button_create(cont);
    lv_obj_add_event_cb(btn2, event_handler, LV_EVENT_ALL, NULL);
    lv_obj_add_flag(btn2, LV_OBJ_FLAG_CHECKABLE);
    lv_obj_set_size(btn2, 140, LV_SIZE_CONTENT);

    label_btn = lv_label_create(btn2);
    lv_label_set_text(label_btn, "REC start");
    lv_obj_center(label_btn);

    audio_record_register_callback(my_record_handler, NULL);
}