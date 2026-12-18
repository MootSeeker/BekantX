#include "mqtt/MqttService.hpp"

#include <cstdio>

extern "C" {
#include "esp_app_desc.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "esp_wifi.h"
#include "mqtt_client.h"
}

namespace {
constexpr const char* TAG = "bkx_mqtt";

constexpr uint32_t SERVICE_PERIOD_MS = 100;
constexpr uint32_t CLIENT_RETRY_MS   = 5000;

uint32_t _now_ms() { return static_cast<uint32_t>(esp_timer_get_time() / 1000); }

size_t _to_size(int value) { return value > 0 ? static_cast<size_t>(value) : 0; }

mqtt::DiscoveryConfig _discovery_config()
{
    mqtt::DiscoveryConfig config;
#if CONFIG_MQTT_HA_DISCOVERY_ENABLED
    config.discovery_prefix = CONFIG_MQTT_HA_DISCOVERY_PREFIX;
#endif
    config.topic_prefix = CONFIG_MQTT_TOPIC_PREFIX;
    config.device_id    = CONFIG_MQTT_DEVICE_ID;
    config.sw_version   = esp_app_get_description()->version;
    config.qos          = CONFIG_MQTT_QOS;
    return config;
}
}

namespace mqtt {

/* ------------------------------------------------------------------ */
/*  Event handlers                                                      */
/* ------------------------------------------------------------------ */

void MqttService::_wifi_event_handler(void* arg, esp_event_base_t /*base*/,
                                       int32_t id, void* /*data*/)
{
    MqttService* self = static_cast<MqttService*>(arg);
    if (id == WIFI_EVENT_STA_DISCONNECTED && self->ip_up_.exchange(false)) {
        self->ip_losses_.fetch_add(1);
        /* Not left to the service task: a remote motion has to stop now. */
        self->cmd_handler_.OnConnectionLost();
        self->_wake_task();
    }
}

void MqttService::_ip_event_handler(void* arg, esp_event_base_t /*base*/,
                                     int32_t /*id*/, void* /*data*/)
{
    MqttService* self = static_cast<MqttService*>(arg);
    self->ip_up_.store(true);
    self->_wake_task();
}

void MqttService::_mqtt_event_handler(void* arg, esp_event_base_t /*base*/,
                                       int32_t /*id*/, void* data)
{
    MqttService* self = static_cast<MqttService*>(arg);
    const esp_mqtt_event_t* event = static_cast<const esp_mqtt_event_t*>(data);

    switch (event->event_id) {
    case MQTT_EVENT_CONNECTED:
        ESP_LOGI(TAG, "MQTT connected to broker");
        self->cmd_handler_.OnConnected();
        self->mqtt_sessions_.fetch_add(1);
        self->mqtt_up_.store(true);
        self->public_state_.store(MqttState::kConnected);
        self->_wake_task();
        break;

    case MQTT_EVENT_DISCONNECTED:
        /* Also sent after every failed connection attempt, only a real loss is worth a stop. */
        if (self->mqtt_up_.exchange(false)) {
            ESP_LOGW(TAG, "MQTT connection lost");
            self->cmd_handler_.OnConnectionLost();
        }
        self->public_state_.store(MqttState::kDisconnected);
        break;

    case MQTT_EVENT_DATA: {
        IncomingMessage message;
        message.topic     = event->topic;
        message.topic_len = _to_size(event->topic_len);
        message.data      = event->data;
        message.data_len  = _to_size(event->data_len);
        message.total_len = _to_size(event->total_data_len);
        message.offset    = _to_size(event->current_data_offset);
        message.retained  = event->retain;
        /* The payload comes from the network and stays out of the log. */
        const CommandResult result = self->cmd_handler_.HandleMessage(message, _now_ms());
        if (result == CommandResult::kAccepted) {
            ESP_LOGI(TAG, "Command accepted");
        } else {
            ESP_LOGW(TAG, "Message ignored: %s", ToString(result));
        }
        break;
    }

    case MQTT_EVENT_ERROR:
        ESP_LOGE(TAG, "MQTT error event");
        self->public_state_.store(MqttState::kError);
        break;

    default:
        break;
    }
}

void MqttService::_wake_task()
{
    const TaskHandle_t task = task_handle_.load();
    if (task != nullptr) {
        xTaskNotifyGive(task);
    }
}

/* ------------------------------------------------------------------ */
/*  Init / Start                                                        */
/* ------------------------------------------------------------------ */

MqttService::MqttService()
    : topics_(CONFIG_MQTT_TOPIC_PREFIX, CONFIG_MQTT_DEVICE_ID)
    , cmd_handler_(topics_.command, CONFIG_MQTT_CMD_QUEUE_DEPTH)
    , state_pub_(*this, topics_)
    , discovery_(_discovery_config())
{
}

void MqttService::Init(MqttCredentialStore& store)
{
    cred_store_ = &store;
    ESP_LOGI(TAG, "MqttService initialised");
}

void MqttService::Start()
{
    TaskHandle_t task = nullptr;
    if (xTaskCreate(_task_entry, "mqtt_svc", 6144, this, 4, &task) != pdPASS) {
        ESP_LOGE(TAG, "Failed to create the service task, MQTT is not available");
        return;
    }
    task_handle_.store(task);

    /* Register WiFi/IP event handlers — separate from WifiManager's handlers */
    ESP_ERROR_CHECK(esp_event_handler_register(WIFI_EVENT, WIFI_EVENT_STA_DISCONNECTED,
                                               &_wifi_event_handler, this));
    ESP_ERROR_CHECK(esp_event_handler_register(IP_EVENT, IP_EVENT_STA_GOT_IP,
                                               &_ip_event_handler, this));
}

MqttState MqttService::GetState() const
{
    return public_state_.load();
}

/* ------------------------------------------------------------------ */
/*  Seam for the link to the STM32                                      */
/* ------------------------------------------------------------------ */

void MqttService::OnDeskReport(const DeskReport& report)
{
    {
        const std::lock_guard<std::mutex> lock(report_mutex_);
        report_  = report;
        link_up_ = true;
    }
    cmd_handler_.SetLinkUp(true);
}

void MqttService::OnLinkDown()
{
    cmd_handler_.SetLinkUp(false);
    const std::lock_guard<std::mutex> lock(report_mutex_);
    link_up_ = false;
}

bool MqttService::PopCommand(DeskCommand& out)
{
    return cmd_handler_.Pop(out, _now_ms());
}

/* ------------------------------------------------------------------ */
/*  Task                                                                */
/* ------------------------------------------------------------------ */

void MqttService::_task_entry(void* arg)
{
    static_cast<MqttService*>(arg)->_run_task();
}

void MqttService::_run_task()
{
    bool     start_failed = false;
    uint32_t failed_at_ms = 0;

    while (true) {
        ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(SERVICE_PERIOD_MS));

        /* The counter is read first: a loss in between shows up as a difference in the next round. */
        const uint32_t ip_losses = ip_losses_.load();
        const bool     ip_up     = ip_up_.load();

        if (mqtt_client_ != nullptr && (!ip_up || ip_losses != client_ip_losses_)) {
            ESP_LOGW(TAG, "Wi-Fi lost, stopping the MQTT client");
            _disconnect_mqtt();
        }
        if (mqtt_client_ == nullptr && ip_up &&
            (!start_failed || _now_ms() - failed_at_ms >= CLIENT_RETRY_MS)) {
            client_ip_losses_ = ip_losses;
            start_failed = !_connect_mqtt();
            failed_at_ms = _now_ms();
        }
        if (mqtt_client_ != nullptr && mqtt_up_.load()) {
            _serve_connection();
        }
    }
}

/* ------------------------------------------------------------------ */
/*  MQTT client management                                              */
/* ------------------------------------------------------------------ */

void MqttService::_load_credentials()
{
    credentials_ = {};
    if (cred_store_ == nullptr || !cred_store_->Load(credentials_)) {
        ESP_LOGI(TAG, "No MQTT credentials in NVS, using Kconfig defaults");
        credentials_ = {};
        snprintf(credentials_.broker_uri, sizeof(credentials_.broker_uri),
                 "%s", CONFIG_MQTT_BROKER_URI_DEFAULT);
    }
}

bool MqttService::_connect_mqtt()
{
    /* Read on every start, the portal may have stored new ones in the meantime. */
    _load_credentials();

    esp_mqtt_client_config_t mqtt_cfg = {};
    mqtt_cfg.broker.address.uri = credentials_.broker_uri;
    mqtt_cfg.credentials.username = credentials_.username[0] ? credentials_.username : nullptr;
    mqtt_cfg.credentials.authentication.password = credentials_.password[0] ? credentials_.password : nullptr;
    mqtt_cfg.session.keepalive = CONFIG_MQTT_KEEPALIVE_SEC;
    /* With a persistent session the broker would keep commands while we are away and deliver them on the
     * next connect, not marked as retained. The desk would move unexpectedly. */
    mqtt_cfg.session.disable_clean_session = false;

    /* LWT: availability topic → "offline" */
    mqtt_cfg.session.last_will.topic   = topics_.available.c_str();
    mqtt_cfg.session.last_will.msg     = "offline";
    mqtt_cfg.session.last_will.msg_len = 7;
    mqtt_cfg.session.last_will.qos     = CONFIG_MQTT_QOS;
    mqtt_cfg.session.last_will.retain  = 1;

    mqtt_client_ = esp_mqtt_client_init(&mqtt_cfg);
    if (!mqtt_client_) {
        ESP_LOGE(TAG, "Failed to init MQTT client");
        public_state_.store(MqttState::kError);
        return false;
    }

    public_state_.store(MqttState::kConnecting);
    esp_err_t err = esp_mqtt_client_register_event(mqtt_client_, MQTT_EVENT_ANY,
                                                   &_mqtt_event_handler, this);
    if (err == ESP_OK) {
        err = esp_mqtt_client_start(mqtt_client_);
    }
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "Failed to start MQTT client: %s", esp_err_to_name(err));
        esp_mqtt_client_destroy(mqtt_client_);
        mqtt_client_ = nullptr;
        public_state_.store(MqttState::kError);
        return false;
    }

    /* The URI may contain credentials, so it is not logged. */
    ESP_LOGI(TAG, "MQTT client started");
    return true;
}

void MqttService::_disconnect_mqtt()
{
    /* Stops the client and waits for its task, so no event arrives after this call. */
    const esp_err_t err = esp_mqtt_client_destroy(mqtt_client_);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "Failed to destroy the MQTT client: %s", esp_err_to_name(err));
    }
    mqtt_client_ = nullptr;
    /* The client reports no disconnect when it is stopped on request. */
    if (mqtt_up_.exchange(false)) {
        cmd_handler_.OnConnectionLost();
    }
    public_state_.store(MqttState::kDisconnected);
}

void MqttService::_serve_connection()
{
    const uint32_t session = mqtt_sessions_.load();
    if (session != served_session_) {
        served_session_ = session;
        subscribed_     = false;
        discovery_next_ = 0;
        state_pub_.OnConnected();
    }

    if (!subscribed_) {
        subscribed_ = esp_mqtt_client_subscribe(mqtt_client_, topics_.command.c_str(), CONFIG_MQTT_QOS) >= 0;
        if (!subscribed_) {
            ESP_LOGW(TAG, "Subscribing to the command topic failed, trying again");
        }
    }

    DeskReport report;
    bool link_up = false;
    {
        const std::lock_guard<std::mutex> lock(report_mutex_);
        report  = report_;
        link_up = link_up_;
    }
    state_pub_.Update(link_up ? &report : nullptr, _now_ms());

#if CONFIG_MQTT_HA_DISCOVERY_ENABLED
    /* One entity per round, so that the state is never held up by all of them. */
    if (discovery_next_ < MqttDiscovery::EntityCount()) {
        DiscoveryMessage message;
        if (discovery_.Build(discovery_next_, message) &&
            PublishRetained(message.topic, message.payload, CONFIG_MQTT_QOS)) {
            ++discovery_next_;
        }
    }
#endif
}

bool MqttService::PublishRetained(const std::string& topic, const std::string& payload, int qos)
{
    const int msg_id = esp_mqtt_client_publish(mqtt_client_, topic.c_str(), payload.c_str(),
                                               static_cast<int>(payload.size()), qos, 1 /* retain */);
    if (msg_id < 0) {
        ESP_LOGW(TAG, "Failed to publish to '%s'", topic.c_str());
        return false;
    }
    return true;
}

}  // namespace mqtt
