cmake_minimum_required(VERSION 3.15)
project(gt9271_driver LANGUAGES C)

# ============================================================================
# Options
# ============================================================================

option(GT9271_STRICT_WARNINGS
    "Treat all compiler warnings as errors when building the GT9271 driver"
    OFF)

option(GT9271_BUILD_TESTS
    "Build the GT9271 test suite"
    OFF)

# ============================================================================
# Library
# ============================================================================

add_library(gt9271 STATIC
    src/ctp.c
    src/ctp_hal.c
    src/ctp_touch.c
    src/ctp_default_config.c
)

target_compile_features(gt9271 PRIVATE c_std_11)

set_target_properties(gt9271 PROPERTIES
    C_EXTENSIONS OFF
)

target_include_directories(gt9271
    PUBLIC
        $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
        $<INSTALL_INTERFACE:include>
    PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}/src
)

# ============================================================================
# Compiler warnings
# ============================================================================
# PRIVATE ensures these flags apply only to the gt9271 target and don't leak
# to consumers who add this project via add_subdirectory().

if(MSVC)
    target_compile_options(gt9271 PRIVATE /W4)

    if(GT9271_STRICT_WARNINGS)
        target_compile_options(gt9271 PRIVATE /WX)
    endif()
else()
    target_compile_options(gt9271 PRIVATE
        # --- Baseline ---
        -Wall
        -Wextra
        -Wpedantic
        -Wshadow
        -Wconversion
        -Wsign-conversion
        -Wcast-qual
        -Wstrict-prototypes
        -Wmissing-prototypes
        -Wundef

        # --- Type and conversion safety ---
        -Wbad-function-cast          # cast applied to function call result
        -Wcast-align                 # cast increases required alignment
        -Wdouble-promotion           # float silently promoted to double (no FPU)
        -Wmissing-braces             # incomplete brace initialization
        -Wmissing-field-initializers # struct initialized with omitted fields

        # --- Control flow and switch safety ---
        -Wimplicit-fallthrough       # switch case falls through unintentionally
        -Wswitch-default             # switch lacks default case
        -Wswitch-enum                # switch on enum missing enumerators

        # --- Memory and pointer safety ---
        -Wnull-dereference           # potential NULL dereference on some path
        -Wvla                        # variable length arrays (MISRA C:2012 Rule 18.6 / banned)

        # --- Declaration hygiene ---
        -Wold-style-definition       # K&R function definitions
        -Wredundant-decls            # duplicate declarations in same scope
        -Wwrite-strings              # string literals treated as const char[]

        # --- Arithmetic ---
        -Wdiv-by-zero                # division by zero in constant expression
    )

    if(GT9271_STRICT_WARNINGS)
        target_compile_options(gt9271 PRIVATE -Werror)
    endif()
endif()

# ============================================================================
# Tests (Must come after the library target is fully defined)
# ============================================================================
# CXX is enabled conditionally so build can be performed without adding 

if(GT9271_BUILD_TESTS)
    enable_language(CXX)
    enable_testing()
    add_subdirectory(test)
endif()
