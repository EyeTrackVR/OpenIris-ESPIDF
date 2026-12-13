#include "sdkconfig.h"
#if CONFIG_GENERAL_INCLUDE_UVC_MODE && CONFIG_IDF_TARGET_ESP32S3
#include "usb_device_uvc.h"
#endif
#include "esp_heap_caps.h"
#include "esp_system.h"
#if CONFIG_IDF_TARGET_ESP32S3
#include "soc/rtc_cntl_reg.h"
#endif
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_camera.h"
#include "CameraManager.hpp"
#include "esp_timer.h"
#include "driver/temperature_sensor.h"
#include "device_commands.hpp"
#include <cstdio>
#include "LEDManager.hpp"
#include "MonitoringManager.hpp"
#include "esp_mac.h"

CommandResult setDeviceModeCommand(std::shared_ptr<DependencyRegistry> registry, const nlohmann::json& json)
{
    if (!json.contains("mode") || !json["mode"].is_number_integer())
    {
        return CommandResult::getErrorResult("Invalid payload - missing or unsupported mode");
    }

    const auto mode = json["mode"].get<int>();
    if (mode < 0 || mode > 2)
    {
        return CommandResult::getErrorResult("Invalid payload - unsupported mode");
    }

    const auto projectConfig = registry->resolve<ProjectConfig>(DependencyType::project_config);
    projectConfig->setDeviceMode(static_cast<StreamingMode>(mode));

    return CommandResult::getSuccessResult("Device mode set");
}

CommandResult updateOTACredentialsCommand(std::shared_ptr<DependencyRegistry> registry, const nlohmann::json& json)
{
    const auto projectConfig = registry->resolve<ProjectConfig>(DependencyType::project_config);
    const auto oldDeviceConfig = projectConfig->getDeviceConfig();
    auto OTALogin = oldDeviceConfig.OTALogin;
    auto OTAPassword = oldDeviceConfig.OTAPassword;
    auto OTAPort = oldDeviceConfig.OTAPort;

    if (json.contains("login") && json["login"].is_string())
    {
        if (const auto newLogin = json["login"].get<std::string>(); strcmp(newLogin.c_str(), "") != 0)
        {
            OTALogin = newLogin;
        }
    }

    if (json.contains("password") && json["password"].is_string())
    {
        OTAPassword = json["password"].get<std::string>();
    }

    if (json.contains("port") && json["port"].is_number_integer())
    {
        if (const auto newPort = json["port"].get<int>(); newPort >= 82)
        {
            OTAPort = newPort;
        }
    }

    projectConfig->setOTAConfig(OTALogin, OTAPassword, OTAPort);
    return CommandResult::getSuccessResult("OTA Config set");
}

CommandResult updateLEDDutyCycleCommand(std::shared_ptr<DependencyRegistry> registry, const nlohmann::json& json)
{
    if (!json.contains("dutyCycle") || !json["dutyCycle"].is_number_integer())
    {
        return CommandResult::getErrorResult("Invalid payload - missing dutyCycle");
    }

    const auto dutyCycle = json["dutyCycle"].get<int>();

    if (dutyCycle < 0 || dutyCycle > 100)
    {
        return CommandResult::getErrorResult("Invalid payload - unsupported dutyCycle");
    }

    const auto projectConfig = registry->resolve<ProjectConfig>(DependencyType::project_config);
    projectConfig->setLEDDUtyCycleConfig(dutyCycle);

    // Try to apply the change live via LEDManager if available
    auto ledMgr = registry->resolve<LEDManager>(DependencyType::led_manager);
    if (ledMgr)
    {
        ledMgr->setExternalLEDDutyCycle(static_cast<uint8_t>(dutyCycle));
    }

    return CommandResult::getSuccessResult("LED duty cycle set");
}

CommandResult restartDeviceCommand()
{
    OpenIrisTasks::ScheduleRestart(2000);
    return CommandResult::getSuccessResult("Device restarted");
}

CommandResult getLEDDutyCycleCommand(std::shared_ptr<DependencyRegistry> registry)
{
    const auto projectConfig = registry->resolve<ProjectConfig>(DependencyType::project_config);
    const auto deviceCfg = projectConfig->getDeviceConfig();
    int duty = deviceCfg.led_external_pwm_duty_cycle;
    const auto json = nlohmann::json{{"led_external_pwm_duty_cycle", duty}};
    return CommandResult::getSuccessResult(json);
}

CommandResult startStreamingCommand()
{
    // since we're trying to kill the serial handler
    // from *inside* the serial handler, we'd deadlock.
    // we can just pass nullptr to the vtaskdelete(),
    // but then we won't get any response, so we schedule a timer instead
    esp_timer_create_args_t args{.callback = activateStreaming, .arg = nullptr, .name = "activateStreaming"};

    esp_timer_handle_t activateStreamingTimer;
    esp_timer_create(&args, &activateStreamingTimer);
    esp_timer_start_once(activateStreamingTimer, pdMS_TO_TICKS(150));
    // streamServer.startStreamServer();
    return CommandResult::getSuccessResult("Streaming starting");
}

CommandResult switchModeCommand(std::shared_ptr<DependencyRegistry> registry, const nlohmann::json& json)
{
    if (!json.contains("mode") || !json["mode"].is_string())
    {
        return CommandResult::getErrorResult("Invalid payload - missing mode");
    }

    auto modeStr = json["mode"].get<std::string>();
    StreamingMode newMode;

    ESP_LOGI("[DEVICE_COMMANDS]", "Switch mode command received with mode: %s", modeStr.c_str());

    if (modeStr == "uvc")
    {
        newMode = StreamingMode::UVC;
    }
    else if (modeStr == "wifi")
    {
        newMode = StreamingMode::WIFI;
    }
    else if (modeStr == "setup" || modeStr == "auto")
    {
        newMode = StreamingMode::SETUP;
    }
    else
    {
        return CommandResult::getErrorResult("Invalid mode - use 'uvc', 'wifi', or 'auto'");
    }

    const auto projectConfig = registry->resolve<ProjectConfig>(DependencyType::project_config);
    ESP_LOGI("[DEVICE_COMMANDS]", "Setting device mode to: %d", (int)newMode);
    projectConfig->setDeviceMode(newMode);

    return CommandResult::getSuccessResult("Device mode switched, restart to apply");
}

CommandResult getDeviceModeCommand(std::shared_ptr<DependencyRegistry> registry)
{
    const auto projectConfig = registry->resolve<ProjectConfig>(DependencyType::project_config);
    StreamingMode currentMode = projectConfig->getDeviceMode();

    const char* modeStr = "unknown";
    switch (currentMode)
    {
    case StreamingMode::UVC:
        modeStr = "UVC";
        break;
    case StreamingMode::WIFI:
        modeStr = "WiFi";
        break;
    case StreamingMode::SETUP:
        modeStr = "Setup";
        break;
    }

    const auto json = nlohmann::json{
        {"mode", modeStr},
        {"value", static_cast<int>(currentMode)},
    };
    return CommandResult::getSuccessResult(json);
}

CommandResult getSerialNumberCommand(std::shared_ptr<DependencyRegistry> /*registry*/)
{
    // Read MAC for STA interface
    uint8_t mac[6] = {0};
    esp_read_mac(mac, ESP_MAC_WIFI_STA);

    char serial_no_sep[13];
    // Serial without separators (12 hex chars)
    std::snprintf(serial_no_sep, sizeof(serial_no_sep), "%02X%02X%02X%02X%02X%02X", mac[0], mac[1], mac[2], mac[3], mac[4], mac[5]);

    char mac_colon[18];
    // MAC with colons
    std::snprintf(mac_colon, sizeof(mac_colon), "%02X:%02X:%02X:%02X:%02X:%02X", mac[0], mac[1], mac[2], mac[3], mac[4], mac[5]);

    const auto json = nlohmann::json{
        {"serial", serial_no_sep},
        {"mac", mac_colon},
    };
    return CommandResult::getSuccessResult(json);
}

CommandResult getLEDCurrentCommand(std::shared_ptr<DependencyRegistry> registry)
{
#if CONFIG_MONITORING_LED_CURRENT
    auto mon = registry->resolve<MonitoringManager>(DependencyType::monitoring_manager);
    if (!mon)
    {
        return CommandResult::getErrorResult("MonitoringManager unavailable");
    }
    float ma = mon->getCurrentMilliAmps();
    const auto json = nlohmann::json{{"led_current_ma", std::format("{:.3f}", static_cast<double>(ma))}};
    return CommandResult::getSuccessResult(json);
#else
    return CommandResult::getErrorResult("Monitoring disabled");
#endif
}

CommandResult getBatteryStatusCommand(std::shared_ptr<DependencyRegistry> registry)
{
#if CONFIG_MONITORING_BATTERY_ENABLE
    auto mon = registry->resolve<MonitoringManager>(DependencyType::monitoring_manager);
    if (!mon)
    {
        return CommandResult::getErrorResult("MonitoringManager unavailable");
    }

    const auto status = mon->getBatteryStatus();
    if (!status.valid)
    {
        return CommandResult::getErrorResult("Battery voltage unavailable");
    }

    const auto json = nlohmann::json{
        {"voltage_mv", std::format("{:.2f}", static_cast<double>(status.voltage_mv))},
        {"percentage", std::format("{:.1f}", static_cast<double>(status.percentage))},
    };
    return CommandResult::getSuccessResult(json);
#else
    return CommandResult::getErrorResult("Battery monitor disabled");
#endif
}

CommandResult getInfoCommand(std::shared_ptr<DependencyRegistry> /*registry*/)
{
    const char* who = CONFIG_GENERAL_BOARD;
    const char* ver = CONFIG_GENERAL_VERSION;
    // Ensure non-null strings
    if (!who)
        who = "";
    if (!ver)
        ver = "";

    const auto json = nlohmann::json{
        {"who_am_i", who},
        {"version", ver},
    };
    return CommandResult::getSuccessResult(json);
}

// Streaming health: frame rate, where each frame's time goes, chip
// temperature and free memory. For tracking down frame-rate drops that build
// up over a session.
CommandResult getUvcStatsCommand()
{
    static temperature_sensor_handle_t tsens = nullptr;
    if (!tsens)
    {
        temperature_sensor_config_t cfg = TEMPERATURE_SENSOR_CONFIG_DEFAULT(20, 100);
        if (temperature_sensor_install(&cfg, &tsens) == ESP_OK)
        {
            temperature_sensor_enable(tsens);
        }
        else
        {
            tsens = nullptr;
        }
    }
    float temp_c = 0;
    if (tsens)
    {
        temperature_sensor_get_celsius(tsens, &temp_c);
    }

    auto json = nlohmann::json{
        {"uptime_s", esp_timer_get_time() / 1000000},
        {"temp_c", static_cast<int>(temp_c)},
        {"heap_free", heap_caps_get_free_size(MALLOC_CAP_INTERNAL)},
        {"heap_min", heap_caps_get_minimum_free_size(MALLOC_CAP_INTERNAL)},
    };
#if CONFIG_GENERAL_INCLUDE_UVC_MODE && CONFIG_IDF_TARGET_ESP32S3
    uvc_stats_t st;
    uvc_device_get_stats(&st);
    json["fps"] = st.fps_x10 / 10.0;
    json["sent"] = st.frames_sent;
    json["no_frame"] = st.no_frame;
    json["get_us"] = {st.get_us_avg, st.get_us_max};
    json["xfer_us"] = {st.xfer_us_avg, st.xfer_us_max};
    json["resyncs"] = st.late_resets;
#endif
    if (sensor_t *cam = esp_camera_sensor_get())
    {
        json["sensor_pid"] = cam->id.PID;
        json["xclk_mhz"] = cam->xclk_freq_hz / 1000000;
    }
    return CommandResult::getSuccessResult(json);
}

// Read or write one sensor register: {"reg": 0x111, "value": 0x80, "mask": 255}.
// reg bit 8 = sensor bank (e.g. 0x111 = CLKRC), else DSP bank (0xD3 = DVP
// pixel clock divider). With "value" it writes and keeps the value across
// stream restarts; without, it only reads. {"clear": true} drops all kept
// values (they apply again from the next stream start).
CommandResult sensorRegCommand(const nlohmann::json& json)
{
    if (json.contains("clear") && json["clear"].is_boolean() && json["clear"].get<bool>())
    {
        cameraClearOverrides();
        return CommandResult::getSuccessResult(nlohmann::json{{"cleared", true}});
    }
    if (!json.contains("reg") || !json["reg"].is_number_integer())
    {
        return CommandResult::getErrorResult("Invalid payload - missing reg");
    }
    const int reg = json["reg"].get<int>();
    if (reg < 0 || reg > 0xFFFF)
    {
        return CommandResult::getErrorResult("Invalid payload - reg out of range");
    }
    sensor_t *cam = esp_camera_sensor_get();
    if (!cam)
    {
        return CommandResult::getErrorResult("Camera unavailable");
    }
    if (json.contains("value") && json["value"].is_number_integer())
    {
        const int mask = json.contains("mask") && json["mask"].is_number_integer() ? json["mask"].get<int>() : 0xFF;
        const int value = json["value"].get<int>();
        if (cameraSetRegOverride(reg, mask, value) < 0)
        {
            return CommandResult::getErrorResult("Register write failed");
        }
    }
    return CommandResult::getSuccessResult(nlohmann::json{{"reg", reg}, {"value", cam->get_reg(cam, reg, 0xFF)}});
}

// Change the camera's input clock live: {"mhz": 24} (6-30).
CommandResult setXclkCommand(const nlohmann::json& json)
{
    if (!json.contains("mhz") || !json["mhz"].is_number_integer())
    {
        return CommandResult::getErrorResult("Invalid payload - missing mhz");
    }
    if (cameraSetXclkOverride(json["mhz"].get<int>()) != 0)
    {
        return CommandResult::getErrorResult("Unsupported clock (6-30 MHz)");
    }
    return CommandResult::getSuccessResult(nlohmann::json{{"xclk_mhz", json["mhz"].get<int>()}});
}

// Set the sensor PLL live (OV5640/OV3660): {"mul":160,"sys_div":2,"pre_div":2,
// "root_2x":0,"pclk_root_div":2,"pclk_div":8} - the same arguments the driver
// uses in set_framesize. Kept across stream restarts like sensor_reg.
CommandResult setPllCommand(const nlohmann::json& json)
{
    auto num = [&](const char *k, int def) {
        return json.contains(k) && json[k].is_number_integer() ? json[k].get<int>() : def;
    };
    const int pll[8] = {
        num("bypass", 0), num("mul", 160), num("sys_div", 4), num("root_2x", 0),
        num("pre_div", 2), num("pclk_root_div", 2), num("pclk_manual", 1), num("pclk_div", 4)};
    if (cameraSetPllOverride(pll) != 0)
    {
        return CommandResult::getErrorResult("PLL rejected by the sensor driver");
    }
    return CommandResult::getSuccessResult(nlohmann::json{
        {"mul", pll[1]}, {"sys_div", pll[2]}, {"pre_div", pll[4]}, {"root_2x", pll[3]},
        {"pclk_root_div", pll[5]}, {"pclk_div", pll[7]}});
}

// Restart into the ROM's USB download mode, as holding BOOT while plugging in
// does, so the firmware can be flashed without touching the button. The reply
// goes out first; the restart follows half a second later.
CommandResult rebootBootloaderCommand()
{
#if CONFIG_IDF_TARGET_ESP32S3
    xTaskCreate([](void *) {
        vTaskDelay(pdMS_TO_TICKS(500));
        REG_WRITE(RTC_CNTL_OPTION1_REG, RTC_CNTL_FORCE_DOWNLOAD_BOOT);
        esp_restart();
    }, "to_bootloader", 2048, nullptr, 5, nullptr);
    return CommandResult::getSuccessResult(nlohmann::json{{"rebooting", "bootloader"}});
#else
    return CommandResult::getErrorResult("Not supported on this chip");
#endif
}
