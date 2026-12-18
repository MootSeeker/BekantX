#pragma once

/**
 * @file mqtt_types.h
 * @brief MQTT credentials.
 *
 * Plain C for cross-boundary use (C portal handler, C++ MQTT service).
 */

#ifdef __cplusplus
extern "C" {
#endif

/* The URI may contain a user name and a password, so none of these fields may be logged. */
typedef struct {
    char broker_uri[128];  /**< e.g. "mqtt://192.168.1.100" */
    char username[65];
    char password[65];
} mqtt_credentials_t;

#ifdef __cplusplus
}
#endif
