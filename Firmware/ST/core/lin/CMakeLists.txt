add_library(bekantx_lin STATIC src/lin_frame.cpp src/lin_master.cpp)
target_include_directories(bekantx_lin PUBLIC include)
target_link_libraries(bekantx_lin PUBLIC bekantx_contracts)
