/*
 * SPDX-FileCopyrightText: 2023-2025 Espressif Systems (Shanghai) CO LTD
 *
 * SPDX-License-Identifier: Apache-2.0
 */
#pragma once

#include "systems/phone/esp_brookesia_phone_app.hpp"

namespace esp_brookesia::apps {

/**
 * @brief AIChats application for displaying the app name on the device screen
 * 
 */
class AIChats: public systems::phone::App {
public:
    /**
     * @brief Get the singleton instance of AIChats
     * 
     * @param use_status_bar Show status bar
     * @param use_navigation_bar Show navigation bar
     * @return AIChats* Singleton instance pointer
     */
    static AIChats *requestInstance(bool use_status_bar = false, bool use_navigation_bar = false);

    /**
     * @brief Destroy the AIChats object
     * 
     */
    ~AIChats();

protected:
    /**
     * @brief Construct a new AIChats object (private to enforce singleton)
     * 
     * @param use_status_bar Show status bar
     * @param use_navigation_bar Show navigation bar
     */
    AIChats(bool use_status_bar, bool use_navigation_bar);

    bool run(void) override;
    bool back(void) override;
    bool close(void) override;
    bool init(void) override;
    bool deinit(void) override;
    bool pause(void) override;
    bool resume(void) override;

private:
    static AIChats *_instance;
};

} // namespace esp_brookesia::apps