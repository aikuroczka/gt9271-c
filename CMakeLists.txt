cmake_minimum_required(VERSION 3.15)

find_package(Git REQUIRED)

execute_process(
    COMMAND git describe --tags --always
    WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
    OUTPUT_VARIABLE GIT_VERSION
    OUTPUT_STRIP_TRAILING_WHITESPACE
)

if(NOT GIT_VERSION)
    set(GIT_VERSION "N/A")
endif() 

project(gt9271_driver LANGUAGES C)

configure_file(
    ${CMAKE_SOURCE_DIR}/include/gt9271/version.h.in
    ${CMAKE_BINARY_DIR}/gt9271/version.h
    @ONLY
)

# 1. Strict Compiler Flags 
# -Wall -Wextra: Enable almost all warnings
# -Wpedantic: Ensure strict ISO C compliance
# -Wshadow: Warn if a variable shadows another
# -Werror: Treat warnings as errors (Force you to fix them)
if(MSVC)
    add_compile_options(/W4 /WX)
else()
    add_compile_options(-Wall -Wextra -Wpedantic -Wshadow -Werror)
endif()

# 2. Define the Library
# We use STATIC because embedded projects usually link everything into one binary
add_library(gt9271 STATIC 
    src/ctp.c
    src/ctp_hal.c
    src/ctp_touch.c
    src/ctp_default_config.c
)

# 3. Include Directories
# PUBLIC means anyone who links to this library also gets these include paths
include_directories(${CMAKE_BINARY_DIR}/generated)
target_include_directories(gt9271 
    SYSTEM PUBLIC  ${CMAKE_CURRENT_SOURCE_DIR}/include
    SYSTEM PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src
)

# 4. Embedded Specifics 
# This prevents the compiler from assuming a standard OS environment exists
set_target_properties(gt9271 PROPERTIES 
    C_STANDARD 11 
    C_STANDARD_REQUIRED ON
)
