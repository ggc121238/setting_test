#include "lvgl.h"
#include "esp_brookesia.hpp"
#include "esp_task.h"
#include "esp_heap_caps.h" // 添加PSRAM支持头文件

#ifdef ESP_UTILS_LOG_TAG
#undef ESP_UTILS_LOG_TAG
#endif
#define ESP_UTILS_LOG_TAG "BS:Recording"
#include "esp_lib_utils.h"
#include "Recording.hpp"
#include <cmath>
#include "record_demo.h"
#include "esp_codec_dev.h"
#include "bsp/esp-bsp.h"

#define APP_NAME "Recording"

using namespace std;
using namespace esp_brookesia::gui;
using namespace esp_brookesia::systems;

LV_IMG_DECLARE(img_app_specanalyzer);

#define APP_NAME "Mic Record"
static esp_codec_dev_handle_t g_mic_codec_dev = NULL;

namespace esp_brookesia::apps
{

    Recording *Recording::_instance = nullptr;

    Recording *Recording::requestInstance(bool use_status_bar, bool use_navigation_bar)
    {
        if (_instance == nullptr)
        {
            _instance = new Recording(use_status_bar, use_navigation_bar);
        }
        return _instance;
    }

    Recording::Recording(bool use_status_bar, bool use_navigation_bar) : App(APP_NAME, &img_app_specanalyzer, true, use_status_bar, use_navigation_bar)
    {
    }

    Recording::~Recording()
    {
    }

    bool Recording::run(void)
    {
        ESP_UTILS_LOGD("Run");
        audio_record_init(g_mic_codec_dev);
        return true;
    }

    bool Recording::back(void)
    {
        ESP_UTILS_LOGD("Back");
        notifyCoreClosed();
        return true;
    }

    bool Recording::close(void)
    {
        ESP_UTILS_LOGD("Close");

        return true;
    }

    bool Recording::init() 
    {
        g_mic_codec_dev =  bsp_audio_codec_microphone_init();

        return true; 
    }
    bool Recording::deinit() 
    { 
        audio_record_deinit();
        return true; 
    }
    bool Recording::pause() 
    { 
        return true; 
    }
    bool Recording::resume() 
    { 
        return true; 
    }

} // namespace esp_brookesia::apps