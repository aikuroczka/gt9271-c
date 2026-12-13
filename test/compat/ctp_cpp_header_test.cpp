/**
 * @file ctp_cpp_header_test.cpp
 * @brief C++ public-header compatibility test.
 * @details Verifies that all public headers are consumable from C++ and that
 * C-linkage symbols resolve correctly against the C-compiled library.
 */

#include <gt9271/ctp.h>
#include <gt9271/ctp_default_config.h>
#include <gt9271/ctp_defs.h>
#include <gt9271/ctp_platform.h>
#include <gt9271/ctp_types.h>
#include <gt9271/ctp_version.h>

#include <cstddef>

/*
 * Complete-type checks without constructing structs that contain const members.
 */
static void ctp_cpp_type_checks() {
  static_assert(sizeof(ctp_device_t) > 0, "ctp_device_t must be complete");
  static_assert(sizeof(ctp_config_t) > 0, "ctp_config_t must be complete");
  static_assert(sizeof(ctp_platform_interface_t) > 0,
                "ctp_platform_interface_t must be complete");
  static_assert(sizeof(ctp_touch_filter_t) > 0,
                "ctp_touch_filter_t must be complete");
  static_assert(sizeof(ctp_touch_t) > 0, "ctp_touch_t must be complete");
  static_assert(sizeof(ctp_touch_list_t) > 0,
                "ctp_touch_list_t must be complete");
  static_assert(sizeof(ctp_error_t) > 0, "ctp_error_t must be complete");
  static_assert(sizeof(ctp_event_t) > 0, "ctp_event_t must be complete");
}

/*
 * Force function prototype resolution. If ctp.h lacks extern "C" guards,
 * these references will produce C++ mangled symbols and fail to link against
 * the C library.
 */
static ctp_error_t (*const g_fn_initialize)(
    ctp_device_t*, const ctp_config_t*) = ctp_initialize;

static ctp_error_t (*const g_fn_check_for_change)(ctp_device_t*,
                                                  bool*) = ctp_check_for_change;

static bool (*const g_fn_get_next_event)(ctp_device_t*,
                                         ctp_touch_t*) = ctp_get_next_event;

static ctp_error_t (*const g_fn_clear_all_events)(ctp_device_t*) =
    ctp_clear_all_events;

static ctp_error_t (*const g_fn_esd_refresh)(const ctp_device_t*) =
    ctp_esd_refresh;

/*
 * Force external data linkage
 */
static const uint_least8_t* const g_config_array = g_ctp_default_config;
static uint_least8_t g_config_length = g_ctp_default_config_len;

/*
 * Macro usability in C++ constant-expression contexts.
 */
static uint_least8_t g_rx_buf[CTP_MAX_TOUCH_POINTS * CTP_BYTES_PER_TOUCH];

int main() {
  ctp_cpp_type_checks();

  (void)g_fn_initialize;
  (void)g_fn_check_for_change;
  (void)g_fn_get_next_event;
  (void)g_fn_clear_all_events;
  (void)g_fn_esd_refresh;
  (void)g_config_array;
  (void)g_config_length;
  (void)g_rx_buf;

  return 0;
}
