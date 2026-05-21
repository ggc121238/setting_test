#include "specAnalyzer_demo.h"
#include <dirent.h>
#include <math.h>

#include "bsp/esp-bsp.h"
#include "esp_log.h"
#include "esp_dsp.h"

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/semphr.h"

#include "esp_system.h"
#include "esp_err.h"
#include "esp_log.h"
#include "esp_timer.h"
#include <malloc.h>


static esp_codec_dev_handle_t mic_codec_dev = NULL;
static TaskHandle_t microphone_read_task_handle = NULL;
static TaskHandle_t image_display_task_handle = NULL;

// Amount of audio channels
#define I2S_CHANNEL_NUM     (2)
// Microphone Sample rate
#define SAMPLE_RATE     (24000)

#define BITS_PER_CHANNEL     16
// Input buffer size
#define BUFFER_PROCESS_SIZE 512

static const char *TAG = "main";

// Buffer to process output spectrum
static float result_data[BUFFER_PROCESS_SIZE];

// Microphone read task
static void microphone_read_task(void *arg)
{
    // Init board microphone
    mic_codec_dev = bsp_audio_codec_microphone_init();
    if (mic_codec_dev == NULL) {
        ESP_LOGE(TAG, "Not possible to initialize microphone!");
        return;
    }

    // Init esp-dsp library to use fft functionality
    esp_err_t ret = dsps_fft2r_init_sc16(NULL, CONFIG_DSP_MAX_FFT_SIZE);
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "Not possible to initialize FFT esp-dsp from library!");
        return;
    }

    esp_codec_dev_sample_info_t fs = {
        .sample_rate = SAMPLE_RATE,
        .channel = I2S_CHANNEL_NUM,
        .channel_mask = 0,
        .bits_per_sample = BITS_PER_CHANNEL,
    };

    int result = esp_codec_dev_open(mic_codec_dev, &fs);
    if (result != ESP_OK) {
        ESP_LOGE(TAG, "Not possible to open microphone!");
        return;
    }
    // Set input microphone gain (from 1 to 100)
    ESP_LOGI(TAG, "Adjust microphone input volume in the code here...");
    result |= esp_codec_dev_set_in_gain(mic_codec_dev, 20.0);
    if (result != ESP_OK) {
        ESP_LOGE(TAG, "Not possible to set up microphone gain!");
        return;
    }

    int audio_chunksize = BUFFER_PROCESS_SIZE;

    // Allocate audio buffer and check for result
    int16_t *audio_buffer = (int16_t *)memalign(16, (audio_chunksize + 16) * sizeof(int16_t) * I2S_CHANNEL_NUM);
    // Allocate buffer for window
    int16_t *wind_buffer = (int16_t *)memalign(16, (audio_chunksize + 16) * sizeof(int16_t) * I2S_CHANNEL_NUM);
    // Generate window and convert it to int16_t
    dsps_wind_blackman_harris_f32(result_data, audio_chunksize);
    for (int i = 0 ; i < audio_chunksize; i++) {
        wind_buffer[i * 2 + 0] = (int16_t)(result_data[i] * 32767);
        wind_buffer[i * 2 + 1] = wind_buffer[i * 2 + 0];
    }

    while (true) {

        // Read audio data from I2S bus
        result = esp_codec_dev_read(mic_codec_dev, audio_buffer, audio_chunksize * sizeof(int16_t) * I2S_CHANNEL_NUM);
        // Multiply input stream with window coefficients
        dsps_mul_s16_ansi(audio_buffer, wind_buffer, audio_buffer, audio_chunksize * 2, 1, 1, 1, 15);

        // Call FFT bit reverse
        dsps_fft2r_sc16_ae32(audio_buffer, audio_chunksize);
        dsps_bit_rev_sc16_ansi(audio_buffer, audio_chunksize);
        // Convert spectrum from two input channels to two
        // spectrums for two channels.
        dsps_cplx2reC_sc16(audio_buffer, audio_chunksize);
        
        // The output data array presented as moving average for input in dB
        for (int i = 0 ; i < audio_chunksize ; i++) {
            float spectrum_sqr = audio_buffer[i * 2 + 0] * audio_buffer[i * 2 + 0] + audio_buffer[i * 2 + 1] * audio_buffer[i * 2 + 1];
            float spectrum_dB = 10 * log10f(0.1 + spectrum_sqr);
            // Multiply with sime coefficient for better view data on screen
            spectrum_dB = 4 * spectrum_dB;
            // Apply moving average of spectrum
            result_data[i] = 0.8 * result_data[i] + 0.2 * spectrum_dB;
        }
        vTaskDelay(10);
    }
}



// Screen image width
#define X_AXIS_SIZE     (360)
// Screen image height
#define Y_AXIS_SIZE     (360)
// ARGB8888: 4 bytes per pixel (B, G, R, A)
#define BYTES_PER_PIXEL (4)

// Raw pixel buffer
static uint8_t *screen_rgb_data = NULL;

// LVGL v9 image descriptor
static lv_image_dsc_t img_screen_rgb = {
    .header = {
        .cf = LV_COLOR_FORMAT_ARGB8888,
        .w  = X_AXIS_SIZE,
        .h  = Y_AXIS_SIZE,
    },
    .data_size = X_AXIS_SIZE * Y_AXIS_SIZE * BYTES_PER_PIXEL,
};

// Color table: blue -> green -> red (in RGB565 component form)
static int8_t colors[3][3] = {
    {127,  127,  127},    // 黑色
    {127, 50, 0},    // 橙黄 (≈0xFFCC33)
    {127, 127, 127}    // 白色
};


// Convert a value in [minval, maxval] to RGB565 packed uint16_t
static uint16_t convert_to_rgb(uint8_t minval, uint8_t maxval, int8_t val)
{
    float i_f = (float)(val - minval) / (float)(maxval - minval) * 2.0f;

    int   Ii = (int)i_f;
    float If = i_f - Ii;

    // Clamp index
    if (Ii > 1) Ii = 1;
    if (Ii < 0) Ii = 0;

    int8_t *c1 = colors[Ii];
    int8_t *c2 = colors[Ii + 1];

    uint16_t res_colors[3];
    res_colors[0] = (uint16_t)(c1[0] + If * (c2[0] - c1[0])); // R (5 bits)
    res_colors[1] = (uint16_t)(c1[1] + If * (c2[1] - c1[1])); // G (6 bits)
    res_colors[2] = (uint16_t)(c1[2] + If * (c2[2] - c1[2])); // B (5 bits)

    return res_colors[2] | (res_colors[1] << 5) | (res_colors[0] << 11);
}

// Helper: write one pixel in ARGB8888 format (LVGL v9 byte order: B, G, R, A)
// rgb565: packed RGB565 value
static void write_pixel_argb8888(int pixel_index, uint16_t rgb565)
{
    // Extract RGB565 components
    uint8_t r5 = (rgb565 >> 11) & 0x1F;
    uint8_t g6 = (rgb565 >>  5) & 0x3F;
    uint8_t b5 = (rgb565      ) & 0x1F;

    // Scale to 8-bit
    uint8_t r8 = (r5 << 3) | (r5 >> 2);
    uint8_t g8 = (g6 << 2) | (g6 >> 4);
    uint8_t b8 = (b5 << 3) | (b5 >> 2);

    int base = pixel_index * BYTES_PER_PIXEL;
    screen_rgb_data[base + 0] = b8;    // B
    screen_rgb_data[base + 1] = g8;    // G
    screen_rgb_data[base + 2] = r8;    // R
    screen_rgb_data[base + 3] = 125;  // A (fully opaque)
}

// Init screen with solid blue
static void spectrum2d_picture_init(void)
{
    // Blue in ARGB8888: B=0xFF, G=0x00, R=0x00, A=0xFF
    for (int i = 0; i < X_AXIS_SIZE * Y_AXIS_SIZE; i++) {
        screen_rgb_data[i * BYTES_PER_PIXEL + 0] = 0xFF; // B
        screen_rgb_data[i * BYTES_PER_PIXEL + 1] = 0x00; // G
        screen_rgb_data[i * BYTES_PER_PIXEL + 2] = 0x00; // R
        screen_rgb_data[i * BYTES_PER_PIXEL + 3] = 0x00; // A
    }
}

// Scroll up by one row and write new spectrum data at the bottom
// result_data[] must be provided externally (FFT output, size >= BUFFER_PROCESS_SIZE)
static void spectrum2d_picture(float *result_data, int buffer_process_size)
{
    int w = img_screen_rgb.header.w;
    int h = img_screen_rgb.header.h;

    // Scroll: copy row y+1 into row y (shift image up by one line)
    for (int y = 0; y < h - 1; y++) {
        memcpy(
            &screen_rgb_data[y * w * BYTES_PER_PIXEL],
            &screen_rgb_data[(y + 1) * w * BYTES_PER_PIXEL],
            w * BYTES_PER_PIXEL
        );
    }

    // Write left channel at the bottom row (inverted order)
    for (int x = 0; x < w / 2; x++) {
        int in_index = w / 2 - x - 1;
        float data = result_data[in_index];

        if (data > 127.0f) data = 127.0f;
        if (data <   0.0f) data =   0.0f;

        uint16_t color_val = convert_to_rgb(0, 128, (int8_t)data);
        int out_index = (h - 1) * w + x;
        write_pixel_argb8888(out_index, color_val);
    }

    // Write right channel at the bottom row
    for (int x = 0; x < w / 2; x++) {
        int in_index = buffer_process_size / 2 + x;
        float data = result_data[in_index];

        if (data > 127.0f) data = 127.0f;
        if (data <   0.0f) data =   0.0f;

        uint16_t color_val = convert_to_rgb(0, 128, (int8_t)data);
        int out_index = (h - 1) * w + (w / 2) + x;
        write_pixel_argb8888(out_index, color_val);
    }
}

// 每帧绘制左右声道柱状图
static void spectrum_bar_picture(float *result_data, int buffer_process_size)
{
    int w = img_screen_rgb.header.w;   // 320
    int h = img_screen_rgb.header.h;   // 240
    int half_w = w / 2;                // 左声道占左半，右声道占右半

    // 清空画布（蓝色背景）
    spectrum2d_picture_init();

    // 柱宽和柱数（左右各自在半屏内）
    int bw = half_w / 30;  // 每侧30根柱，可调整
    if (bw < 3) bw = 3;
    int num_bars = half_w / bw;
    if (num_bars > 128) num_bars = 128;

    // 左声道：result_data[0 ~ buffer_process_size/2 - 1]，镜像显示
    for (int bar = 0; bar < num_bars; bar++) {
        int in_index = num_bars - bar - 1;  // 镜像（低频在中间）
        float data = result_data[in_index];
        if (data > 127.0f) data = 127.0f;
        if (data <   0.0f) data =   0.0f;

        int bar_h = (int)(data / 127.0f * h);  // 柱高
        int x_start = bar * bw;

        uint16_t color = convert_to_rgb(0, 128, (int8_t)data);

        // 从底部向上绘制柱子
        for (int y = h - bar_h; y < h; y++) {
            for (int x = x_start; x < x_start + bw - 1; x++) {
                int pixel_index = y * w + x;
                write_pixel_argb8888(pixel_index, color);
            }
        }
    }

    // 右声道：result_data[buffer_process_size/2 ~ buffer_process_size - 1]
    for (int bar = 0; bar < num_bars; bar++) {
        int in_index = buffer_process_size / 2 + bar;
        float data = result_data[in_index];
        if (data > 127.0f) data = 127.0f;
        if (data <   0.0f) data =   0.0f;

        int bar_h = (int)(data / 127.0f * h);
        int x_start = half_w + bar * bw;

        uint16_t color = convert_to_rgb(0, 128, (int8_t)data);

        for (int y = h - bar_h; y < h; y++) {
            for (int x = x_start; x < x_start + bw - 1; x++) {
                int pixel_index = y * w + x;
                write_pixel_argb8888(pixel_index, color);
            }
        }
    }
}


// 弧度转角度
#define RAD2DEG(rad) ((rad) * 180.0f / M_PI)
// 角度转弧度
#define DEG2RAD(deg) ((deg) * M_PI / 180.0f)

// 快速绘制单个像素（简化复用）
static inline void draw_pixel(int x, int y, uint16_t color, int w, int h) {
    if (x >= 0 && x < w && y >= 0 && y < h) {
        int pixel_index = y * w + x;
        write_pixel_argb8888(pixel_index, color);
    }
}

// 绘制实心扇形柱（核心：按角度区间填充）
static void draw_sector_bar(int center_x, int center_y, 
                           float start_angle, float end_angle,
                           int inner_r, int outer_r, 
                           uint16_t color, int w, int h) {
    // 遍历半径（从内到外）
    for (int r = inner_r; r <= outer_r; r++) {
        // 遍历角度（从起始到结束，步长0.5°保证无间隙）
        for (float a = start_angle; a <= end_angle; a += DEG2RAD(0.5f)) {
            int x = center_x + (int)(r * cos(a));
            int y = center_y + (int)(r * sin(a));
            draw_pixel(x, y, color, w, h);
            // 额外填充相邻像素，避免锯齿
            draw_pixel(x+1, y, color, w, h);
            draw_pixel(x, y+1, color, w, h);
            draw_pixel(x+1, y+1, color, w, h);
        }
    }
}

// 每帧绘制左右声道弧形柱状图（左右半圆显示）
static void spectrum_bar_picture_circle(float *result_data, int buffer_process_size)
{
    int w = img_screen_rgb.header.w;   // 360
    int h = img_screen_rgb.header.h;   // 360
    
    // 清空画布（蓝色背景）
    spectrum2d_picture_init();

    // 弧形参数配置（核心：按角度区间绘制，无精度误差）
    int center_x = w / 2;              // 屏幕中心X (180)
    int center_y = h / 2;              // 屏幕中心Y (180)
    int inner_radius = 145;            // 内圆半径（直径290）
    int max_outer_radius = 175;        // 最大外圆半径（不超360屏幕）
    int num_bars = 40;                 // 每侧柱子数量
    float angle_step = 180.0f / num_bars;  // 每个柱子的角度宽度
    // 每个柱子的角度余量（避免柱子间间隙）
    float angle_margin = DEG2RAD(1.4f);

    // ---------------------- 左声道：左半圆（90°~270°） ----------------------
    for (int bar = 0; bar < num_bars; bar++) {
        int in_index = num_bars - bar - 1;  // 镜像（低频在中间）
        float data = result_data[in_index];
        
        // 数据范围限制
        data = fmaxf(0.0f, fminf(127.0f, data));

        // 计算当前柱子的外半径（高度）
        float height_ratio = data / 127.0f;
        int current_outer_r = inner_radius + (int)(height_ratio * (max_outer_radius - inner_radius));
        current_outer_r = fmaxf(inner_radius + 1, current_outer_r); // 至少1像素高度

        // 【关键修改1】左半圆角度区间调整为 90°~270°（屏幕左侧）
        float start_angle = DEG2RAD(90.0f + bar * angle_step) + angle_margin;
        float end_angle = DEG2RAD(90.0f + (bar + 1) * angle_step) - angle_margin;

        // 柱子颜色（根据高度变化）
        uint16_t color = convert_to_rgb(0, 128, (int8_t)data);

        // 绘制实心扇形柱（无间隙、不歪斜）
        draw_sector_bar(center_x, center_y, start_angle, end_angle,
                       inner_radius, current_outer_r, color, w, h);
    }

    // ---------------------- 右声道：右半圆（270°~90°，即-90°~90°） ----------------------
    for (int bar = 0; bar < num_bars; bar++) {
        int in_index = buffer_process_size / 2 + bar;
        float data = result_data[in_index];
        
        // 数据范围限制
        data = fmaxf(0.0f, fminf(127.0f, data));

        // 计算当前柱子的外半径（高度）
        float height_ratio = data / 127.0f;
        int current_outer_r = inner_radius + (int)(height_ratio * (max_outer_radius - inner_radius));
        current_outer_r = fmaxf(inner_radius + 1, current_outer_r); // 至少1像素高度

        // 【关键修改2】右半圆角度区间调整为 270°~90°（屏幕右侧，等价于-90°~90°）
        // 计算方式：270° + bar*angle_step → 对应屏幕右侧从下到上
        float start_angle = DEG2RAD(270.0f + bar * angle_step) + angle_margin;
        float end_angle = DEG2RAD(270.0f + (bar + 1) * angle_step) - angle_margin;

        // 柱子颜色（根据高度变化）
        uint16_t color = convert_to_rgb(0, 128, (int8_t)data);

        // 绘制实心扇形柱（无间隙、不歪斜）
        draw_sector_bar(center_x, center_y, start_angle, end_angle,
                       inner_radius, current_outer_r, color, w, h);
    }
}


static void image_display_task(void *arg)
{

    img_screen_rgb.data =  screen_rgb_data;

    spectrum2d_picture_init();

    lv_obj_t *img1 = NULL;
    bsp_display_lock(-1);
    img1 = lv_image_create(lv_screen_active());
    lv_image_set_src(img1, &img_screen_rgb);
    lv_obj_align(img1, LV_ALIGN_CENTER, 0, 0);
    bsp_display_unlock();
    
    for (;;) {

        spectrum_bar_picture_circle(result_data, BUFFER_PROCESS_SIZE);

        bsp_display_lock(-1);
        lv_image_set_src(img1, &img_screen_rgb);
        lv_obj_invalidate(img1);
        bsp_display_unlock();

        vTaskDelay(pdMS_TO_TICKS(100));
    }
}

esp_err_t specAnalyzer_demo_run(esp_codec_dev_handle_t dev) 
{
    if(dev == NULL)
    {
        mic_codec_dev = dev;
        ESP_LOGE(TAG,"esp_codec_dev_handle_t == NULL");
        return ESP_FAIL;
    }

    screen_rgb_data = (uint8_t *)heap_caps_malloc(
        X_AXIS_SIZE * Y_AXIS_SIZE * BYTES_PER_PIXEL,
        MALLOC_CAP_SPIRAM
    );
    if(screen_rgb_data == NULL)
    {
        ESP_LOGE(TAG,"screen_rgb_data == NULL");
        return ESP_FAIL;
    }

    int ret_val = xTaskCreatePinnedToCore(&microphone_read_task, "Microphone read Task", 8 * 1024, NULL, 3, &microphone_read_task_handle, 0);
    if (ret_val != pdPASS) {
        ESP_LOGE(TAG, "Not possible to allocate microphone task, ret_val = %i", ret_val);
        return ESP_FAIL;
    }

    ret_val = xTaskCreatePinnedToCore(&image_display_task, "Draw task", 10 * 1024, NULL, 5, &image_display_task_handle, 1);
    if (ret_val != pdPASS) {
        ESP_LOGE(TAG, "Not possible to allocate microphone task, ret_val= %i", ret_val);
        return ESP_FAIL;
    }

    return ESP_OK;
}

void specAnalyzer_demo_pause(void) 
{
    vTaskSuspend(microphone_read_task_handle);
    vTaskSuspend(image_display_task_handle);
}

void specAnalyzer_demo_resume(void) 
{
    vTaskResume(microphone_read_task_handle);
    vTaskResume(image_display_task_handle);
}

void specAnalyzer_demo_stop(void) 
{
    vTaskDelete(microphone_read_task_handle);
    microphone_read_task_handle = NULL;
    vTaskDelete(image_display_task_handle);
    image_display_task_handle = NULL;
}