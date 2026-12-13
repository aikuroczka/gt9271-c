add_executable(ctp_unit_tests
    ctp_unit_tests.c
    test_config.c
)

target_link_libraries(ctp_unit_tests PRIVATE gt9271)

target_compile_features(ctp_unit_tests PRIVATE c_std_11)

set_target_properties(ctp_unit_tests PROPERTIES
    C_STANDARD 11
    C_STANDARD_REQUIRED ON
    C_EXTENSIONS OFF
)

if(NOT MSVC)
    target_compile_options(ctp_unit_tests PRIVATE
        -Wall
        -Wextra
        -Wpedantic
        -Werror
    )
endif()

add_test(NAME ctp_unit_tests COMMAND ctp_unit_tests)
