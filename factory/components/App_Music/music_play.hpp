/*
 * SPDX-FileCopyrightText: 2023-2025 Espressif Systems (Shanghai) CO LTD
 *
 * SPDX-License-Identifier: Apache-2.0
 */
#pragma once
#include "systems/phone/esp_brookesia_phone_app.hpp"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "lvgl.h" 

namespace esp_brookesia::apps
{
    class PhoneMusic : public systems::phone::App
    {
    public:
        static PhoneMusic *requestInstance(bool use_status_bar = false, bool use_navigation_bar = false);
        ~PhoneMusic();

        using systems::phone::App::endRecordResource;
        using systems::phone::App::startRecordResource;

    protected:
        PhoneMusic(bool use_status_bar, bool use_navigation_bar);
        bool run(void) override;
        bool back(void) override;
        bool close(void) override;
        bool init(void) override;
        bool deinit(void) override;
        bool pause(void) override;
        bool resume(void) override;

    private:
        static PhoneMusic *_instance;

    };


} // namespace esp_brookesia::apps