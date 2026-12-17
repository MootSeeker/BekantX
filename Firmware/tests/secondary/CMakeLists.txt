# Hardware-independent logic of the ESP32-C3 firmware. The end-to-end tests link the same library.
set(ESP_COMPONENTS "${FW_ROOT}/ESP32C3/BekantX/components")
find_library(CJSON_LIBRARY cjson REQUIRED)

add_library(bekantx_mqtt_core STATIC
    "${ESP_COMPONENTS}/bekantx_mqtt/src/MqttCommandHandler.cpp"
    "${ESP_COMPONENTS}/bekantx_mqtt/src/MqttDiscovery.cpp"
    "${ESP_COMPONENTS}/bekantx_mqtt/src/MqttStatePublisher.cpp")
target_include_directories(bekantx_mqtt_core PUBLIC "${ESP_COMPONENTS}/bekantx_mqtt/include")
target_link_libraries(bekantx_mqtt_core PUBLIC bekantx_contracts "${CJSON_LIBRARY}")

bekantx_add_test(test_secondary LABEL secondary
    SOURCES test_main.cpp test_commands.cpp test_state.cpp test_discovery.cpp test_wifi_retry.cpp
    LIBS bekantx_mqtt_core)
target_include_directories(test_secondary PRIVATE "${ESP_COMPONENTS}/bekantx_application/include")
