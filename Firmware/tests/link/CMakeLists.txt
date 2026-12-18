bekantx_add_test(test_link LABEL link
    SOURCES test_link_server.cpp test_link_commands.cpp test_link_fuzz.cpp
    LIBS bekantx_link_server bekantx_common)
