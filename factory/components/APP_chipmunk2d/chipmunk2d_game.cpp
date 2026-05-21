/*
 * SPDX-FileCopyrightText: 2023-2025 Espressif Systems (Shanghai) CO LTD
 *
 * SPDX-License-Identifier: Apache-2.0
 */
#include "chipmunk2d_game.hpp"
#include "lvgl.h"
#include "esp_brookesia.hpp"

#include "esp_lib_utils.h"
#include "esp_check.h"
#include "esp_log.h"
#ifdef ESP_UTILS_LOG_TAG
#undef ESP_UTILS_LOG_TAG
#endif
#define ESP_UTILS_LOG_TAG "PhoneChipmunk2d"

#include "chipmunk_demo.h"
#include "chipmunk_demo_1/chipmunk_demo_1.h"
#include "bsp/esp-bsp.h"

LV_IMG_DECLARE(img_app_qmi8658ball);

#define APP_NAME "Chipmunk2d"

namespace esp_brookesia::apps
{

    PhoneChipmunk2d *PhoneChipmunk2d::_instance = nullptr;

    PhoneChipmunk2d *PhoneChipmunk2d::requestInstance(bool use_status_bar, bool use_navigation_bar)
    {
        if (_instance == nullptr)
        {
            _instance = new PhoneChipmunk2d(use_status_bar, use_navigation_bar);
        }
        return _instance;
    }

    PhoneChipmunk2d::PhoneChipmunk2d(bool use_status_bar, bool use_navigation_bar) : App(APP_NAME, &img_app_qmi8658ball, true, use_status_bar, use_navigation_bar),
                                                                                _calib_label(nullptr),
                                                                                _calib_progress_label(nullptr),
                                                                                _calib_progress_bar(nullptr),
                                                                                _screen_area({0}),
                                                                                _qmi8658_dev(nullptr),
                                                                                _update_task_handle(nullptr),
                                                                                _calibration_task_handle(nullptr),
                                                                                _i2c_bus(nullptr),
                                                                                _calibration_done(false),
                                                                                _recalibration_requested(false),
                                                                                _accel_bias_x(0.0f),
                                                                                _accel_bias_y(0.0f),
                                                                                _display_width(0),
                                                                                _display_height(0),
                                                                                _calib_state(CALIB_IDLE),
                                                                                _calib_progress(0)
    {
    }
    PhoneChipmunk2d::~PhoneChipmunk2d()
    {
    }



    bool PhoneChipmunk2d::run(void)
    {
        ESP_UTILS_LOGD("Run");

        _screen_area = getVisualArea();
        _display_width = _screen_area.x2 - _screen_area.x1;
        _display_height = _screen_area.y2 - _screen_area.y1;

        create_ui_elements();

        _calib_state = CALIB_RUNNING;
        _calib_progress = 0;

        xTaskCreatePinnedToCore(
            calibration_task,
            "calibration_task",
            4096,
            this,
            5, // 较高优先级
            &_calibration_task_handle,
            1);

        //start_chipmunk_esp_example_1(_qmi8658_dev);
        return true;
    }

    bool PhoneChipmunk2d::back(void)
    {
        ESP_UTILS_LOGD("Back");
        // If the app needs to exit, call notifyCoreClosed() to notify the core to close the app
        ESP_UTILS_CHECK_FALSE_RETURN(notifyCoreClosed(), false, "Notify core closed failed");
        return true;
    }

    bool PhoneChipmunk2d::close()
    {
        ESP_UTILS_LOGD("Close");
        if (_update_task_handle)
        {
            vTaskDelete(_update_task_handle);
            _update_task_handle = nullptr;
        }
        if (_calib_label)
        {
            lv_obj_delete(_calib_label);
            _calib_label = nullptr;
        }
        if (_calib_progress_label)
        {
            lv_obj_delete(_calib_progress_label);
            _calib_progress_label = nullptr;
        }
        if (_calib_progress_bar)
        {
            lv_obj_delete(_calib_progress_bar);
            _calib_progress_bar = nullptr;
        }
        stop_block_demo();

        chipmunk_game_deinit();
        return true;
    }

    bool PhoneChipmunk2d::init()
    {
        ESP_UTILS_LOGD("Init");
        _qmi8658_dev = bsp_qmi8658_drv_init();
        return true;
    }

    bool PhoneChipmunk2d::deinit()
    {
        ESP_UTILS_LOGD("Deinit");
        return true;
    }

    bool PhoneChipmunk2d::pause()
    {
        ESP_UTILS_LOGD("Pause");
        chipmunk_game_pause();
        return true;
    }

    bool PhoneChipmunk2d::resume()
    {
        ESP_UTILS_LOGD("Resume");
        chipmunk_game_resume();
        return true;
    }


    void PhoneChipmunk2d::create_ui_elements(void)
    {

        _calib_progress_bar = lv_bar_create(lv_scr_act());
        lv_obj_set_size(_calib_progress_bar, 200, 20);
        lv_obj_align(_calib_progress_bar, LV_ALIGN_CENTER, 0, -20);
        lv_bar_set_range(_calib_progress_bar, 0, 100);

        _calib_progress_label = lv_label_create(lv_scr_act());
        lv_label_set_text(_calib_progress_label, "Calibrating... 0%");
        lv_obj_align_to(_calib_progress_label, _calib_progress_bar, LV_ALIGN_OUT_BOTTOM_MID, 0, 10);

        _calib_label = lv_label_create(lv_scr_act());
        lv_label_set_text(_calib_label, "Press BOOT button to recalibrate");
        lv_obj_align(_calib_label, LV_ALIGN_TOP_MID, 0, 10);
        lv_obj_add_flag(_calib_label, LV_OBJ_FLAG_HIDDEN);

    }
    
    void PhoneChipmunk2d::calibration_task(void *arg)
    {
        PhoneChipmunk2d *app = static_cast<PhoneChipmunk2d *>(arg);
        app->perform_level_calibration();
    }

    void PhoneChipmunk2d::perform_level_calibration(void)
    {
        qmi8658_data_t data;
        const int CALIB_SAMPLES = 200;
        float sum_x = 0.0f, sum_y = 0.0f;
        float max_x = -10.0f, min_x = 10.0f;
        float max_y = -10.0f, min_y = 10.0f;

        ESP_LOGE("sss","Starting level calibration...");

        // if (_calibration_ui_update_timer == nullptr)
        // {
        //     _calibration_ui_update_timer = lv_timer_create(calibration_ui_update_timer_cb, 100, this);
        // }

        for (int i = 0; i < CALIB_SAMPLES; i++)
        {
            if (qmi8658_read_sensor_data(_qmi8658_dev, &data) == ESP_OK)
            {
                sum_x += data.accelX;
                sum_y += data.accelY;

                max_x = fmaxf(max_x, data.accelX);
                min_x = fminf(min_x, data.accelX);
                max_y = fmaxf(max_y, data.accelY);
                min_y = fminf(min_y, data.accelY);
            }

            if (i % 10 == 0)
            {
                _calib_progress = (i * 100) / CALIB_SAMPLES;
                update_calibration_ui();
            }

            vTaskDelay(pdMS_TO_TICKS(10));
        }

        float range_x = max_x - min_x;
        float range_y = max_y - min_y;

        if (range_x > 0.1f || range_y > 0.1f)
        {
            ESP_LOGE("sss","Calibration unstable (X: %.4f, Y: %.4f)", range_x, range_y);
            _calib_state = CALIB_FAILED;
            _calibration_done = false;
        }
        else
        {
            _accel_bias_x = sum_x / CALIB_SAMPLES;
            _accel_bias_y = sum_y / CALIB_SAMPLES;
            _calib_state = CALIB_DONE;
            _calibration_done = true;
            ESP_LOGE("sss","Calibration complete. Bias X: %.4f, Y: %.4f", _accel_bias_x, _accel_bias_y);
        }

        // if (_calibration_ui_update_timer)
        // {
        //     lv_timer_del(_calibration_ui_update_timer);
        //     _calibration_ui_update_timer = nullptr;
        // }

        update_calibration_ui();

        // 清理任务
        _calibration_task_handle = nullptr;
        vTaskDelete(NULL);

    }

    void PhoneChipmunk2d::calibration_ui_update_timer_cb(lv_timer_t *timer)
    {
        PhoneChipmunk2d *app = static_cast<PhoneChipmunk2d *>(timer->user_data);
        app->update_calibration_ui();
    }

    void PhoneChipmunk2d::update_calibration_ui(void)
    {

        switch (_calib_state)
        {
            case CALIB_RUNNING:
                if (_calib_progress_bar)
                    lv_bar_set_value(_calib_progress_bar, _calib_progress, LV_ANIM_OFF);
                if (_calib_progress_label)
                    lv_label_set_text_fmt(_calib_progress_label, "Calibrating... %d%%", _calib_progress);
                break;

            case CALIB_DONE:
                if (_calib_progress_label)
                    lv_label_set_text(_calib_progress_label, "Calibration complete!");

                if (_calib_progress_bar)
                    lv_obj_add_flag(_calib_progress_bar, LV_OBJ_FLAG_HIDDEN);
                if (_calib_progress_label)
                    lv_obj_add_flag(_calib_progress_label, LV_OBJ_FLAG_HIDDEN);

                //start_chipmunk_esp_example(_qmi8658_dev);
                start_chipmunk_esp_example_1(_qmi8658_dev);
                break;

            case CALIB_FAILED:
                if (_calib_progress_label)
                    lv_label_set_text(_calib_progress_label, "Calibration failed! Retrying...");
                bsp_display_unlock();
                vTaskDelay(pdMS_TO_TICKS(1000));
                _calib_state = CALIB_RUNNING;
                _calib_progress = 0;
                xTaskCreatePinnedToCore(
                    calibration_task,
                    "calibration_retry",
                    4096,
                    this,
                    5,
                    &_calibration_task_handle,
                    1);
                return;

            default:
                break;
        }

    }

    ESP_UTILS_REGISTER_PLUGIN_WITH_CONSTRUCTOR(systems::base::App, PhoneChipmunk2d, APP_NAME, []()
    {
        return std::shared_ptr<PhoneChipmunk2d>(PhoneChipmunk2d::requestInstance(), [](PhoneChipmunk2d * p) {});
    })
} // namespace esp_brookesia::apps