# Host build of all hardware-independent firmware code and its tests.
# Use Firmware/tools/check.sh, which also enables the sanitizers.
cmake_minimum_required(VERSION 3.22)
project(bekantx_host_tests CXX C)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
enable_testing()

add_compile_options(-Wall -Wextra -Wconversion -Wshadow -Werror -fsanitize=address,undefined
                    -fno-sanitize-recover=all -fno-omit-frame-pointer)
add_link_options(-fsanitize=address,undefined)

find_package(doctest REQUIRED)
get_filename_component(FW_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/.." ABSOLUTE)

add_library(bekantx_contracts INTERFACE)
target_include_directories(bekantx_contracts INTERFACE "${FW_ROOT}/contracts/include")

# bekantx_add_test(<name> LABEL <label> SOURCES <files> LIBS <targets>)
# Exactly one source defines DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN.
function(bekantx_add_test name)
    cmake_parse_arguments(T "" "LABEL" "SOURCES;LIBS" ${ARGN})
    add_executable(${name} ${T_SOURCES})
    target_link_libraries(${name} PRIVATE bekantx_contracts doctest::doctest ${T_LIBS})
    add_test(NAME ${name} COMMAND ${name})
    set_tests_properties(${name} PROPERTIES LABELS "${T_LABEL}" TIMEOUT 120)
endfunction()

# Libraries: target name bekantx_<module>, public include directory <module>/include.
foreach(dir common ST/core/lin ST/core/desk ST/core/hmi ST/core/link ST/core/storage)
    if(EXISTS "${FW_ROOT}/${dir}/CMakeLists.txt")
        string(REPLACE "/" "_" bin "${dir}")
        add_subdirectory("${FW_ROOT}/${dir}" "${CMAKE_BINARY_DIR}/lib_${bin}")
    endif()
endforeach()

# Tests, one directory per owner and module. sim comes first: others link against it.
foreach(dir smoke sim protocol lin desk hmi link storage secondary e2e)
    if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/${dir}/CMakeLists.txt")
        add_subdirectory(${dir})
    endif()
endforeach()
