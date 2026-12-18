bekantx_add_test(test_protocol LABEL protocol
    SOURCES test_frame.cpp test_payloads.cpp test_corruption.cpp
    LIBS bekantx_common)
