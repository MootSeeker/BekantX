#include "application/Application.hpp"
#include "application/StatusIndicator.hpp"
#include "application/wifi/WifiManager.hpp"
#include "mqtt/MqttCredentialStore.hpp"
#include "mqtt/MqttService.hpp"
#include "drivers/LedDriver.hpp"
#include "drivers/LedAnimator.hpp"

extern "C" {
#include "drivers/driver_registry.h"
#include "libs/library_registry.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
}

#include "esp_log.h"

namespace {
constexpr const char *TAG = "bkx_app";

constexpr uint32_t LED_RMT_RESOLUTION  = 10000000;  /* 10 MHz */
constexpr uint32_t LED_TICK_INTERVAL   = 16;         /* ~60 Hz */
}

namespace application {

/**
 * @brief Runs the main application loop for BekantX.§
 */
void BekantXApplication::Run()
{
    ESP_LOGI(TAG, "Starting BekantX application layer");

    // Initialize libraries and drivers before starting the core runtime
    LibraryInit();
    DriverInit();

    /* Initialize LED subsystem */
    static drivers::LedDriver led;
    LedTransportConfig led_cfg = {
        .gpio_num         = CONFIG_BEKANTX_LED_GPIO,
        .num_leds         = CONFIG_BEKANTX_LED_COUNT,
        .rmt_resolution_hz = LED_RMT_RESOLUTION,
    };
    esp_err_t ret = led.Init(led_cfg);
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "LED driver init failed: %s", esp_err_to_name(ret));
    }

    static drivers::LedAnimator animator(led);
    static StatusIndicator status(led, animator);

    status.SetStatus(DeviceStatus::kBooting);

    /* Initialise the Wi-Fi manager, which also sets up NVS and the event loop */
    static mqtt::MqttCredentialStore mqtt_cred_store;
    static WifiManager wifi;
    wifi.Init(status, &mqtt_cred_store);

    /* The MQTT service connects when Wi-Fi is up. It starts first, so it cannot miss that event.
     * Until the link to the STM32 calls OnDeskReport(), the desk stays "offline" and commands are
     * discarded. */
    static mqtt::MqttService mqtt;
    mqtt.Init(mqtt_cred_store);
    mqtt.Start();

    wifi.Start();

    /* LED animation loop — runs in the main task context */
    while (true) {
        uint32_t now = static_cast<uint32_t>(esp_timer_get_time() / 1000);
        status.Tick(now);
        vTaskDelay(pdMS_TO_TICKS(LED_TICK_INTERVAL));
    }
}

}  // namespace application
