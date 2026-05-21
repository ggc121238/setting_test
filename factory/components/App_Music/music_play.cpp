/*
 * SPDX-FileCopyrightText: 2023-2025 Espressif Systems (Shanghai) CO LTD
 *
 * SPDX-License-Identifier: Apache-2.0
 */
#include "music_play.hpp"
#include "lvgl.h"
#include "esp_brookesia.hpp"
#include "esp_lib_utils.h"
#include "bsp/esp-bsp.h"
#include "bsp/display.h"
#include "esp_lib_utils.h"


#include "bsp/esp-bsp.h"
#include "lvgl_music_init/lvgl_music.h"
#include "bsp_board_extra.h"
#include "specAnalyzer_demo.h"

#ifdef ESP_UTILS_LOG_TAG
#undef ESP_UTILS_LOG_TAG
#endif
#define ESP_UTILS_LOG_TAG "BS:PhoneMusic"

static generic_file_list_t mp3_files;
static esp_codec_dev_handle_t s_mic_codec_dev = NULL;
LV_IMG_DECLARE(img_app_musicplayer);

#define APP_NAME "Music"

namespace esp_brookesia::apps
{

    PhoneMusic *PhoneMusic::_instance = nullptr;

    PhoneMusic *PhoneMusic::requestInstance(bool use_status_bar, bool use_navigation_bar)
    {
        if (_instance == nullptr)
        {
            _instance = new PhoneMusic(use_status_bar, use_navigation_bar);
        }
        return _instance;
    }

    PhoneMusic::PhoneMusic(bool use_status_bar, bool use_navigation_bar) : App(APP_NAME, &img_app_musicplayer, true, use_status_bar, use_navigation_bar)
    {
    }

    PhoneMusic::~PhoneMusic()
    {

    }

    bool PhoneMusic::init(void)
    {
        ESP_UTILS_LOGD("Init");

        Audio_Play_Init();
        s_mic_codec_dev =  bsp_audio_codec_microphone_init();
        return true;
    }

    bool PhoneMusic::run(void)
    {
        ESP_UTILS_LOGD("Run");

        esp_err_t err = get_file_list_by_ext("/sdcard/music",".mp3",&mp3_files);
        if (err == ESP_OK) {
            for (int i = 0; i < mp3_files.count; i++) {
                printf("MP3[%d]: %s\n", i, mp3_files.list[i]);
            }
        }
        init_music_ui_screen(lv_screen_active(),&mp3_files);

        specAnalyzer_demo_run(s_mic_codec_dev);

        return true;
    }

    bool PhoneMusic::back(void)
    {
        ESP_UTILS_LOGD("Back");
        ESP_UTILS_CHECK_FALSE_RETURN(notifyCoreClosed(), false, "Notify core closed failed");
        return true;
    }

    bool PhoneMusic::close(void)
    {
        ESP_UTILS_LOGD("Close");
        Audio_Stop_Play();
        specAnalyzer_demo_stop();
        return true;
    }

    bool PhoneMusic::deinit(void)
    {
        ESP_UTILS_LOGD("Deinit");
        return true;
    }

    bool PhoneMusic::pause(void)
    {
        ESP_UTILS_LOGD("Pause");
        specAnalyzer_demo_pause();
        return true;
    }

    bool PhoneMusic::resume(void)
    {
        ESP_UTILS_LOGD("Resume");
        specAnalyzer_demo_resume();
        return true;
    }

}