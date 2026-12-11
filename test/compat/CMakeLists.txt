# ============================================================================
# Header compatibility tests
# ============================================================================
# These are not behavioral tests. They verify that public headers are
# consumable from C99 and C++ and that external symbols link correctly.
# ----------------------------------------------------------------------------

if(NOT MSVC)
    add_executable(ctp_c99_header_test
        ctp_c99_header_test.c
    )

    target_link_libraries(ctp_c99_header_test PRIVATE gt9271)

    set_target_properties(ctp_c99_header_test PROPERTIES
        C_STANDARD 99
        C_STANDARD_REQUIRED ON
        C_EXTENSIONS OFF
    )

    target_compile_options(ctp_c99_header_test PRIVATE
        -Wall
        -Wextra
        -Wpedantic
        -Werror
    )

    add_test(NAME ctp_c99_header_test COMMAND ctp_c99_header_test)
endif()

add_executable(ctp_cpp_header_test
    ctp_cpp_header_test.cpp
)

target_link_libraries(ctp_cpp_header_test PRIVATE gt9271)

target_compile_features(ctp_cpp_header_test PUBLIC cxx_std_11)

target_compile_options(ctp_cpp_header_test PRIVATE
    $<$<NOT:$<CXX_COMPILER_ID:MSVC>>:-Wall;-Wextra;-Wpedantic;-Werror>
    $<$<CXX_COMPILER_ID:MSVC>:/W4;/permissive->
)

add_test(NAME ctp_cpp_header_test COMMAND ctp_cpp_header_test)
