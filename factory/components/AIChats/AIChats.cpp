/*
 * SPDX-FileCopyrightText: 2023-2025 Espressif Systems (Shanghai) CO LTD
 *
 * SPDX-License-Identifier: Apache-2.0
 */
#include "AIChats.hpp"
#include "lvgl.h"
#include "esp_brookesia.hpp"
#include "esp_ota_ops.h"
#include "esp_system.h"
#ifdef ESP_UTILS_LOG_TAG
#undef ESP_UTILS_LOG_TAG
#endif
#define ESP_UTILS_LOG_TAG "BS:AIChats"
#include "esp_lib_utils.h"

LV_IMG_DECLARE(img_app_aichats);

#define APP_NAME "AIChats"

namespace esp_brookesia::apps
{

    AIChats *AIChats::_instance = nullptr;

    AIChats *AIChats::requestInstance(bool use_status_bar, bool use_navigation_bar)
    {
        if (_instance == nullptr)
        {
            _instance = new AIChats(use_status_bar, use_navigation_bar);
        }
        return _instance;
    }

    AIChats::AIChats(bool use_status_bar, bool use_navigation_bar) : App(APP_NAME, &img_app_aichats, true, use_status_bar, use_navigation_bar)
    {
    }

    AIChats::~AIChats()
    {
    }

    bool AIChats::run(void)
    {
        ESP_UTILS_LOGD("Run");

        const esp_partition_t *update_partition = esp_partition_find_first(ESP_PARTITION_TYPE_APP, ESP_PARTITION_SUBTYPE_APP_OTA_0, NULL);
        if (update_partition == NULL)
        {
            ESP_LOGE("APP_SWITCH", "未找到子工程分区（ota_0）");
        }

        const esp_partition_t *current_boot_part = esp_ota_get_boot_partition();
        if (current_boot_part->address == update_partition->address)
        {
            ESP_LOGI("APP_SWITCH", "已从sub_app分区启动，无需修改");
        }
        else
        {
            esp_err_t err = esp_ota_set_boot_partition(update_partition);
            if (err == ESP_OK)
            {
                ESP_LOGI("APP_SWITCH", "成功设置sub_app为启动分区，即将重启...");
                esp_restart();
            }
            else
            {
                ESP_LOGE("APP_SWITCH", "设置启动分区失败: %s", esp_err_to_name(err));
            }
        }

        return true;
    }

    bool AIChats::back(void)
    {
        ESP_UTILS_LOGD("Back");
        // If the app needs to exit, call notifyCoreClosed() to notify the core to close the app
        ESP_UTILS_CHECK_FALSE_RETURN(notifyCoreClosed(), false, "Notify core closed failed");
        return true;
    }

    bool AIChats::close(void)
    {
        ESP_UTILS_LOGD("Close");
        return true;
    }

    bool AIChats::init()
    {
        ESP_UTILS_LOGD("Init");
        return true;
    }

    bool AIChats::deinit()
    {
        ESP_UTILS_LOGD("Deinit");
        return true;
    }

    bool AIChats::pause()
    {
        ESP_UTILS_LOGD("Pause");
        return true;
    }

    bool AIChats::resume()
    {
        ESP_UTILS_LOGD("Resume");
        return true;
    }
} // namespace esp_brookesia::apps