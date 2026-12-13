set(cmd_requires ProjectConfig nlohmann-json CameraManager OpenIrisTasks wifiManager Helpers LEDManager Monitoring esp_timer esp_driver_tsens)
if ("$ENV{IDF_TARGET}" STREQUAL "esp32s3")
  list(APPEND cmd_requires usb_device_uvc)
endif()

idf_component_register(
  SRCS 
    "CommandManager/CommandManager.cpp"
    "CommandManager/CommandResult.cpp"
    "CommandManager/CommandSchema.cpp"
    "CommandManager/commands/simple_commands.cpp"
    "CommandManager/commands/camera_commands.cpp"
    "CommandManager/commands/wifi_commands.cpp"
    "CommandManager/commands/config_commands.cpp"
    "CommandManager/commands/mdns_commands.cpp"
    "CommandManager/commands/device_commands.cpp"
    "CommandManager/commands/scan_commands.cpp"
  INCLUDE_DIRS
     "CommandManager"
     "CommandManager/commands"
  REQUIRES ${cmd_requires}
)