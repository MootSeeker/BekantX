# Code shared by both firmwares. Built as an ESP-IDF component (name: common) or as the plain CMake
# library bekantx_common; the latter needs the target bekantx_contracts from the including project.
set(COMMON_SOURCES "src/link_codec.cpp")

if(ESP_PLATFORM)
    idf_component_register(SRCS ${COMMON_SOURCES}
                           INCLUDE_DIRS "../contracts/include")
else()
    add_library(bekantx_common STATIC ${COMMON_SOURCES})
    target_link_libraries(bekantx_common PUBLIC bekantx_contracts)
endif()
