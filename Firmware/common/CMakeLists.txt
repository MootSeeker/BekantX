# Small helpers without hardware access. Needs the target bekantx_contracts from the including project.
add_library(bekantx_common STATIC src/crc16.cpp)
target_link_libraries(bekantx_common PUBLIC bekantx_contracts)
