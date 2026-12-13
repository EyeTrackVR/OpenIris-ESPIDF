#pragma once
#ifndef CAMERAMANAGER_HPP
#define CAMERAMANAGER_HPP

#include "driver/gpio.h"
#include "esp_camera.h"
#include "esp_log.h"
#include "esp_psram.h"
#include "sdkconfig.h"

#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"

#include <ProjectConfig.hpp>
#include <StateManager.hpp>

#define OV5640_XCLK_FREQ_HZ CONFIG_CAMERA_WIFI_XCLK_FREQ

// Live sensor tuning (the `sensor_reg` / `set_xclk` commands). The driver
// rewrites the clock registers whenever the frame size is set, which happens
// at every stream start, so overrides are kept and re-applied after it.
// `reg` uses the driver's encoding: bit 8 set = sensor bank, clear = DSP bank.
int cameraSetRegOverride(int reg, int mask, int value);
int cameraSetXclkOverride(int mhz);
// Sensor PLL, as the driver's set_pll takes it (OV5640/OV3660 only).
int cameraSetPllOverride(const int (&pll)[8]);
void cameraClearOverrides();
void cameraReapplyOverrides();

class CameraManager
{
   private:
    sensor_t* camera_sensor;
    std::shared_ptr<ProjectConfig> projectConfig;
    QueueHandle_t eventQueue;
    camera_config_t config;

   public:
    CameraManager(std::shared_ptr<ProjectConfig> projectConfig, QueueHandle_t eventQueue);
    int setCameraResolution(framesize_t frameSize);
    bool setupCamera();
    int setVFlip(int direction);
    int setHFlip(int direction);
    int setVieWindow(int offsetX, int offsetY, int outputX, int outputY);

   private:
    void loadConfigData();
    void setupCameraPinout();
    void setupCameraSensor();
};

#endif  // CAMERAMANAGER_HPP