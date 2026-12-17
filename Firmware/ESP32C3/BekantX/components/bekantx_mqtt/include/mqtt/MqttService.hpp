#pragma once

#include <atomic>
#include <cstdint>
#include <mutex>
#include <string>

#include "esp_event.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

struct esp_mqtt_client;
typedef struct esp_mqtt_client *esp_mqtt_client_handle_t;

#include "mqtt/IMqttPort.hpp"
#include "mqtt/MqttCommandHandler.hpp"
#include "mqtt/MqttCredentialStore.hpp"
#include "mqtt/MqttDiscovery.hpp"
#include "mqtt/MqttStatePublisher.hpp"
#include "mqtt/mqtt_types.h"

namespace mqtt {

/** @brief Publicly observable MQTT connection states. */
enum class MqttState : uint8_t {
    kDisconnected,
    kConnecting,
    kConnected,
    kError,
};

/**
 * @class MqttService
 * @brief Runs the MQTT client and connects it with the hardware-independent logic: MqttCommandHandler
 *        for commands, MqttStatePublisher for state and availability, MqttDiscovery for Home Assistant.
 *
 * Event handlers only set flags and counters, and the service task compares them with what it has done
 * so far. Unlike queued events, a flag cannot get lost. Commands go from the MQTT task directly into the
 * command handler and do not depend on the service task, which may wait for the network.
 */
class MqttService : private IMqttPort {
public:
    MqttService();

    /**
     * @brief Initialise the MQTT service.
     * @param store    Reference to MqttCredentialStore to load broker credentials.
     */
    void Init(MqttCredentialStore& store);

    /** @brief Start the task and register the event handlers.  Call after Init and before Wi-Fi starts. */
    void Start();

    /** @brief Thread-safe read of the current MQTT state. */
    MqttState GetState() const;

    /* ---- Seam for the link to the STM32. Thread-safe, never waits for the network. ---- */

    /** @brief The STM32 answered: makes the desk available and commands possible. Call on every poll. */
    void OnDeskReport(const DeskReport& report);

    /** @brief The STM32 does not answer (initial state): "offline", commands are discarded. */
    void OnLinkDown();

    /** @brief Next validated command, a stop always first.  See DeskCommand::stop_reason. */
    bool PopCommand(DeskCommand& out);

private:
    /* Task entry and main loop */
    static void _task_entry(void* arg);
    void        _run_task();

    /* ESP-IDF event handlers */
    static void _wifi_event_handler(void* arg, esp_event_base_t base,
                                    int32_t id, void* data);
    static void _ip_event_handler(void* arg, esp_event_base_t base,
                                  int32_t id, void* data);
    static void _mqtt_event_handler(void* arg, esp_event_base_t base,
                                    int32_t id, void* data);

    void _wake_task();

    /* Actions of the service task */
    void _load_credentials();
    bool _connect_mqtt();
    void _disconnect_mqtt();
    void _serve_connection();
    bool PublishRetained(const std::string& topic, const std::string& payload, int qos) override;

    /* ---- members ---- */
    const MqttTopics    topics_;
    MqttCommandHandler  cmd_handler_;

    /* Written by event handlers */
    std::atomic<bool>      ip_up_{false};
    std::atomic<uint32_t>  ip_losses_{0};
    std::atomic<bool>      mqtt_up_{false};
    std::atomic<uint32_t>  mqtt_sessions_{0};
    std::atomic<MqttState> public_state_{MqttState::kDisconnected};

    /* Written by the link */
    std::mutex  report_mutex_;
    DeskReport  report_ = {};
    bool        link_up_ = false;

    /* Used by the service task only */
    MqttStatePublisher        state_pub_;
    MqttDiscovery             discovery_;
    MqttCredentialStore*      cred_store_ = nullptr;
    mqtt_credentials_t        credentials_ = {};
    esp_mqtt_client_handle_t  mqtt_client_ = nullptr;
    uint32_t                  client_ip_losses_ = 0;  /* ip_losses_ when the client was started */
    uint32_t                  served_session_ = 0;    /* mqtt_sessions_ the flags below belong to */
    bool                      subscribed_ = false;
    size_t                    discovery_next_ = 0;

    std::atomic<TaskHandle_t> task_handle_{nullptr};
};

}  // namespace mqtt
