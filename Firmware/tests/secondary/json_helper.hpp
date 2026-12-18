#pragma once

#include <cjson/cJSON.h>
#include <doctest/doctest.h>

#include <memory>
#include <string>

namespace test {

struct JsonDeleter {
    void operator()(cJSON* item) const { cJSON_Delete(item); }
};

struct Json {
    std::unique_ptr<cJSON, JsonDeleter> root;

    // Strict: the text is one JSON object and nothing else.
    explicit Json(const std::string& text) : root(cJSON_ParseWithOpts(text.c_str(), nullptr, 1)) {
        REQUIRE_MESSAGE(cJSON_IsObject(root.get()), text);
    }
    const cJSON* Get(const char* name) const { return cJSON_GetObjectItemCaseSensitive(root.get(), name); }
    bool Has(const char* name) const { return Get(name) != nullptr; }
    std::string String(const char* name) const {
        REQUIRE_MESSAGE(cJSON_IsString(Get(name)), name);
        return Get(name)->valuestring;
    }
    double Number(const char* name) const {
        REQUIRE_MESSAGE(cJSON_IsNumber(Get(name)), name);
        return Get(name)->valuedouble;
    }
    bool IsNull(const char* name) const { return cJSON_IsNull(Get(name)) != 0; }
};

}  // namespace test
