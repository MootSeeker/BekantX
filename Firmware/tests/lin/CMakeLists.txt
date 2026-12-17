bekantx_add_test(test_lin LABEL lin
    SOURCES test_main.cpp test_lin_frame.cpp test_lin_startup.cpp test_lin_runtime.cpp test_desk_sim.cpp
    LIBS bekantx_lin bekantx_desk_sim)
