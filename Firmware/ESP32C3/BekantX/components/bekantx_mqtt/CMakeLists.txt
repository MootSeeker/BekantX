# MqttCommandHandler, MqttStatePublisher and MqttDiscovery have no ESP-IDF dependency. They are also built
# on the PC by Firmware/tests/secondary.
idf_component_register(SRCS
                       "src/MqttCredentialStore.cpp"
                       "src/MqttCommandHandler.cpp"
                       "src/MqttStatePublisher.cpp"
                       "src/MqttDiscovery.cpp"
                       "src/MqttService.cpp"
                       INCLUDE_DIRS "include"
                       REQUIRES bekantx_contracts
                                esp_common log nvs_flash
                                esp_event esp_wifi
                                esp_timer esp_app_format)
