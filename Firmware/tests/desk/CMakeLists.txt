bekantx_add_test(test_desk LABEL desk
    SOURCES test_main.cpp test_desk_motion.cpp test_desk_faults.cpp
    LIBS bekantx_desk bekantx_desk_sim)
