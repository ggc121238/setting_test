#pragma once

#include "bsp/esp-bsp.h"

#ifdef __cplusplus
extern "C" {
#endif

esp_err_t specAnalyzer_demo_run(esp_codec_dev_handle_t dev);
void specAnalyzer_demo_pause(void);
void specAnalyzer_demo_resume(void);
void specAnalyzer_demo_stop(void);

#ifdef __cplusplus
}
#endif
