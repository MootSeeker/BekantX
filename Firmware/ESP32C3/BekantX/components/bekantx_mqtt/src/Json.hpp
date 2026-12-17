#pragma once

#include <memory>
#include <string>

// The ESP-IDF component and the Ubuntu package install the header in different places.
#if __has_include(<cjson/cJSON.h>)
#include <cjson/cJSON.h>
#else
#include "cJSON.h"
#endif

namespace mqtt {

struct JsonDeleter {
    void operator()(cJSON* item) const { cJSON_Delete(item); }
};
using JsonPtr = std::unique_ptr<cJSON, JsonDeleter>;

/** Serialises without whitespace. Empty on lack of memory. */
inline std::string PrintJson(const cJSON* item)
{
    std::string text;
    char* raw = cJSON_PrintUnformatted(item);
    if (raw != nullptr) {
        text = raw;
        cJSON_free(raw);
    }
    return text;
}

}  // namespace mqtt
