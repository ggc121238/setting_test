#pragma once

#include "systems/phone/esp_brookesia_phone_app.hpp"
#include <dirent.h>
#include <stdlib.h>
#include <string.h>
#include "bsp/esp-bsp.h"

namespace esp_brookesia::apps
{

    class PhoneChipmunk2d : public systems::phone::App
    {
    public:
        static PhoneChipmunk2d *requestInstance(bool use_status_bar = true, bool use_navigation_bar = false);
        ~PhoneChipmunk2d();

    protected:
        PhoneChipmunk2d(bool use_status_bar, bool use_navigation_bar);
        bool run(void) override;
        bool back(void) override;
        bool close(void) override;
        bool init(void) override;
        bool deinit(void) override;
        bool pause(void) override;
        bool resume(void) override;

        
    private:
        static PhoneChipmunk2d *_instance;

        // LVGL UI元素（按初始化列表顺序排列）
        lv_obj_t *_calib_label = nullptr;
        lv_obj_t *_calib_progress_label = nullptr;
        lv_obj_t *_calib_progress_bar = nullptr;
        lv_area_t _screen_area = {0};

        // 传感器和任务相关（按初始化列表顺序排列）
        qmi8658_dev_t *_qmi8658_dev;
        TaskHandle_t _update_task_handle;
        TaskHandle_t _calibration_task_handle; // 校准任务句柄
        i2c_master_bus_handle_t _i2c_bus;
        bool _calibration_done;
        bool _recalibration_requested;

        // 校准参数（按初始化列表顺序排列）
        float _accel_bias_x;
        float _accel_bias_y;
        int _display_width;
        int _display_height;

        enum CalibState
        {
            CALIB_IDLE,
            CALIB_RUNNING,
            CALIB_DONE,
            CALIB_FAILED
        } _calib_state;
        // 添加校准进度变量
        int _calib_progress;

        void update_calibration_ui(void);

        // 私有方法
        void create_ui_elements(void);
        void perform_level_calibration(void);

        static void calibration_task(void *arg); // 校准任务函数
        static void calibration_ui_update_timer_cb(lv_timer_t *timer);
    };

} // namespace esp_brookesia::apps
