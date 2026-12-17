#include "application/wifi/WifiManager.hpp"
#include "application/StatusIndicator.hpp"
#include "mqtt/MqttCredentialStore.hpp"

#include <cstring>
#include <cstdio>

extern "C" {
#include "esp_log.h"
#include "esp_wifi.h"
#include "esp_event.h"
#include "nvs_flash.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "libs/provisioning/captive_portal_http.h"
#include "libs/provisioning/dns_hijack.h"
}

namespace {
constexpr const char *TAG = "bkx_wifi";
constexpr UBaseType_t EVENT_QUEUE_DEPTH = 8;

void _post(QueueHandle_t queue, const wifi_mgr_event_t& evt)
{
    if (xQueueSend(queue, &evt, 0) != pdTRUE) {
        ESP_LOGE(TAG, "Event queue full, event %d lost", static_cast<int>(evt.type));
    }
}
}

namespace application {

/* ------------------------------------------------------------------ */
/*  Static ESP-IDF event handlers                                       */
/* ------------------------------------------------------------------ */

void WifiManager::_wifi_event_handler(void *arg, esp_event_base_t /*base*/,
                                       int32_t id, void * /*data*/)
{
    WifiManager *self = static_cast<WifiManager *>(arg);
    wifi_mgr_event_t evt = {};

    if (id == WIFI_EVENT_STA_START) {
        evt.type = WIFI_MGR_EVT_STA_STARTED;
        _post(self->event_queue_, evt);
    } else if (id == WIFI_EVENT_STA_DISCONNECTED) {
        evt.type = WIFI_MGR_EVT_DISCONNECTED;
        _post(self->event_queue_, evt);
    }
}

void WifiManager::_ip_event_handler(void *arg, esp_event_base_t /*base*/,
                                     int32_t /*id*/, void * /*data*/)
{
    WifiManager *self = static_cast<WifiManager *>(arg);
    wifi_mgr_event_t evt = {};
    evt.type = WIFI_MGR_EVT_GOT_IP;
    _post(self->event_queue_, evt);
}

/* ------------------------------------------------------------------ */
/*  Init                                                                */
/* ------------------------------------------------------------------ */

void WifiManager::Init(StatusIndicator& status,
                       mqtt::MqttCredentialStore* mqtt_store)
{
    status_     = &status;
    mqtt_store_ = mqtt_store;
    event_queue_ = xQueueCreate(EVENT_QUEUE_DEPTH, sizeof(wifi_mgr_event_t));

    /* NVS — erase on corruption (first boot or partition mismatch) */
    esp_err_t err = nvs_flash_init();
    if (err == ESP_ERR_NVS_NO_FREE_PAGES || err == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        ESP_LOGW(TAG, "NVS partition corrupt, erasing");
        ESP_ERROR_CHECK(nvs_flash_erase());
        ESP_ERROR_CHECK(nvs_flash_init());
    }

    /* Network interface + event loop (global singletons, safe to call once) */
    ESP_ERROR_CHECK(esp_netif_init());
    ESP_ERROR_CHECK(esp_event_loop_create_default());

    sta_netif_ = esp_netif_create_default_wifi_sta();
    ap_netif_  = esp_netif_create_default_wifi_ap();

    /* Wi-Fi driver */
    wifi_init_config_t cfg = WIFI_INIT_CONFIG_DEFAULT();
    ESP_ERROR_CHECK(esp_wifi_init(&cfg));

    /* Register event handlers — they only post to queue, no state changes */
    ESP_ERROR_CHECK(esp_event_handler_register(WIFI_EVENT, ESP_EVENT_ANY_ID,
                                               &_wifi_event_handler, this));
    ESP_ERROR_CHECK(esp_event_handler_register(IP_EVENT, IP_EVENT_STA_GOT_IP,
                                               &_ip_event_handler, this));

    ESP_LOGI(TAG, "WifiManager initialised");
}

/* ------------------------------------------------------------------ */
/*  Start                                                               */
/* ------------------------------------------------------------------ */

void WifiManager::Start()
{
    xTaskCreate(_task_entry, "wifi_mgr", 4096, this, 5, &task_handle_);
}

WifiState WifiManager::GetState() const
{
    return public_state_.load();
}

void WifiManager::ForceProvisioning()
{
    force_portal_ = true;
}

/* ------------------------------------------------------------------ */
/*  Task                                                                */
/* ------------------------------------------------------------------ */

void WifiManager::_task_entry(void *arg)
{
    static_cast<WifiManager *>(arg)->_run_task();
}

void WifiManager::_run_task()
{
    WifiCredentials creds = {};

    if (!force_portal_ && store_.Load(creds)) {
        _enter_connecting(creds, true);
    } else {
        force_portal_ = false;
        _enter_portal();
    }

    wifi_mgr_event_t evt = {};
    while (true) {
        const TickType_t wait = (state_ == State::kConnecting) ? _phase_remaining() : portMAX_DELAY;

        if (xQueueReceive(event_queue_, &evt, wait) == pdTRUE) {
            _dispatch_event(evt);
        } else if (state_ == State::kConnecting && _phase_remaining() == 0) {
            if (attempt_running_) {
                ESP_LOGW(TAG, "Connect timeout");
                esp_wifi_disconnect();  /* its event arrives during the backoff and is ignored there */
                _on_connect_failure();
            } else {
                _start_attempt();
            }
        }
    }
}

/* ------------------------------------------------------------------ */
/*  Event dispatcher                                                    */
/* ------------------------------------------------------------------ */

void WifiManager::_dispatch_event(const wifi_mgr_event_t& evt)
{
    switch (state_) {

    case State::kConnecting:
        if (evt.type == WIFI_MGR_EVT_GOT_IP) {
            _on_connected();

        } else if (evt.type == WIFI_MGR_EVT_STA_STARTED && attempt_running_) {
            /* Fresh wifi_start — now safe to connect */
            ESP_LOGI(TAG, "STA started, connecting to '%s'", current_creds_.ssid);
            if (esp_wifi_connect() != ESP_OK) {
                _on_connect_failure();
            }

        } else if (evt.type == WIFI_MGR_EVT_DISCONNECTED && attempt_running_) {
            _on_connect_failure();
        }
        break;

    case State::kConnected:
        if (evt.type == WIFI_MGR_EVT_DISCONNECTED) {
            ESP_LOGW(TAG, "Disconnected, reconnecting");
            state_ = State::kConnecting;
            public_state_.store(WifiState::kConnecting);
            if (status_) { status_->SetStatus(DeviceStatus::kConnecting); }
            retry_.Reset(creds_proven_);
            _start_attempt();
        }
        break;

    case State::kPortal:
        if (evt.type == WIFI_MGR_EVT_SAVE_CREDS) {
            WifiCredentials new_creds = {};
            snprintf(new_creds.ssid,     sizeof(new_creds.ssid),     "%s", evt.ssid);
            snprintf(new_creds.password, sizeof(new_creds.password), "%s", evt.password);

            /* Save MQTT credentials if provided */
            if (mqtt_store_ && evt.mqtt_uri[0] != '\0') {
                mqtt_credentials_t mqtt_creds = {};
                snprintf(mqtt_creds.broker_uri, sizeof(mqtt_creds.broker_uri), "%s", evt.mqtt_uri);
                snprintf(mqtt_creds.username,   sizeof(mqtt_creds.username),   "%s", evt.mqtt_user);
                snprintf(mqtt_creds.password,   sizeof(mqtt_creds.password),   "%s", evt.mqtt_pass);
                mqtt_store_->Save(mqtt_creds);
            }

            _stop_portal();
            /* Stored only once they have worked. Otherwise a typo would be retried forever, with no way
             * back to the portal. */
            _enter_connecting(new_creds, false);
        }
        /* All other events ignored while in portal mode */
        break;

    default:
        break;
    }
}

/* ------------------------------------------------------------------ */
/*  State transitions                                                   */
/* ------------------------------------------------------------------ */

void WifiManager::_enter_connecting(const WifiCredentials& creds, bool proven)
{
    memcpy(&current_creds_, &creds, sizeof(WifiCredentials));
    creds_proven_ = proven;
    state_ = State::kConnecting;
    public_state_.store(WifiState::kConnecting);
    if (status_) { status_->SetStatus(DeviceStatus::kConnecting); }

    /* Always do a clean start when switching to STA mode */
    if (wifi_started_) {
        esp_wifi_stop();
        wifi_started_ = false;
    }
    retry_.Reset(proven);
    _start_attempt();
}

void WifiManager::_start_attempt()
{
    _begin_phase(true, CONFIG_WIFI_MGR_CONNECT_TIMEOUT_MS);
    /* After a start, WIFI_EVENT_STA_START → _dispatch_event → esp_wifi_connect() */
    const esp_err_t err = wifi_started_ ? esp_wifi_connect() : _start_station();
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "Starting the connection failed: %s", esp_err_to_name(err));
        _on_connect_failure();
    }
}

esp_err_t WifiManager::_start_station()
{
    wifi_config_t sta_cfg = {};
    /*
     * wifi_sta_config_t fields are fixed-size uint8_t arrays (32 / 64 bytes).
     * Null-termination is not required by ESP-IDF — strncpy fills the
     * remainder with zeros which is the expected format.
     */
    strncpy(reinterpret_cast<char *>(sta_cfg.sta.ssid),
            current_creds_.ssid, sizeof(sta_cfg.sta.ssid));
    strncpy(reinterpret_cast<char *>(sta_cfg.sta.password),
            current_creds_.password, sizeof(sta_cfg.sta.password));

    esp_err_t err = esp_wifi_set_mode(WIFI_MODE_STA);
    if (err == ESP_OK) { err = esp_wifi_set_config(WIFI_IF_STA, &sta_cfg); }
    if (err == ESP_OK) { err = esp_wifi_start(); }
    wifi_started_ = (err == ESP_OK);
    return err;
}

void WifiManager::_on_connected()
{
    ESP_LOGI(TAG, "Connected to '%s'", current_creds_.ssid);
    if (!creds_proven_) {
        store_.Save(current_creds_);
        creds_proven_ = true;
    }
    attempt_running_ = false;
    state_ = State::kConnected;
    public_state_.store(WifiState::kConnected);
    if (status_) { status_->SetStatus(DeviceStatus::kConnected); }
}

void WifiManager::_begin_phase(bool attempt, uint32_t duration_ms)
{
    attempt_running_ = attempt;
    phase_start_     = xTaskGetTickCount();
    phase_ticks_     = pdMS_TO_TICKS(duration_ms);
}

TickType_t WifiManager::_phase_remaining() const
{
    const TickType_t elapsed = xTaskGetTickCount() - phase_start_;
    return elapsed < phase_ticks_ ? phase_ticks_ - elapsed : 0;
}

void WifiManager::_enter_portal()
{
    state_ = State::kPortal;
    public_state_.store(WifiState::kPortal);
    if (status_) { status_->SetStatus(DeviceStatus::kWifiPortal); }

    /* Mode must be set before esp_wifi_set_config(WIFI_IF_AP, ...) */
    ESP_ERROR_CHECK(esp_wifi_set_mode(WIFI_MODE_APSTA));

    _configure_softap();

    if (!wifi_started_) {
        ESP_ERROR_CHECK(esp_wifi_start());
        wifi_started_ = true;
    }

    if (dns_hijack_start() != ESP_OK) {
        ESP_LOGE(TAG, "DNS hijack start failed");
    } else {
        dns_running_ = true;
    }

    if (portal_http_start(&httpd_, event_queue_) != ESP_OK) {
        ESP_LOGE(TAG, "HTTP portal start failed");
        httpd_ = nullptr;
    }

    ESP_LOGI(TAG, "Provisioning portal active");
}

void WifiManager::_stop_portal()
{
    if (httpd_) {
        portal_http_stop(httpd_);
        httpd_ = nullptr;
    }
    if (dns_running_) {
        dns_hijack_stop();
        dns_running_ = false;
    }
    ESP_LOGI(TAG, "Portal stopped");
}

void WifiManager::_on_connect_failure()
{
    const WifiRetryPolicy::Decision next = retry_.OnFailure();
    if (next.open_portal) {
        ESP_LOGE(TAG, "The new credentials do not work, returning to the provisioning portal");
        attempt_running_ = false;
        if (wifi_started_) {
            esp_wifi_stop();
            wifi_started_ = false;
        }
        _enter_portal();
        return;
    }
    ESP_LOGW(TAG, "Connect failed, retrying in %" PRIu32 " ms", next.delay_ms);
    _begin_phase(false, next.delay_ms);
}

void WifiManager::_configure_softap()
{
    uint8_t mac[6] = {};
    /* MAC may not be readable before wifi_init — fall back to zeros if needed */
    esp_wifi_get_mac(WIFI_IF_AP, mac);

    wifi_config_t ap_cfg = {};
    snprintf(reinterpret_cast<char *>(ap_cfg.ap.ssid),
             sizeof(ap_cfg.ap.ssid),
             "%s%02X%02X",
             CONFIG_WIFI_MGR_AP_SSID_PREFIX, mac[4], mac[5]);
    ap_cfg.ap.ssid_len     = static_cast<uint8_t>(
        strlen(reinterpret_cast<char *>(ap_cfg.ap.ssid)));
    ap_cfg.ap.channel      = CONFIG_WIFI_MGR_AP_CHANNEL;
    ap_cfg.ap.authmode     = WIFI_AUTH_OPEN;
    ap_cfg.ap.max_connection = CONFIG_WIFI_MGR_AP_MAX_CONN;

    ESP_ERROR_CHECK(esp_wifi_set_config(WIFI_IF_AP, &ap_cfg));
    ESP_LOGI(TAG, "SoftAP SSID: '%s'", ap_cfg.ap.ssid);
}

}  // namespace application
