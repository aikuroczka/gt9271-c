/**
 * @file ctp_c99_header_test.c
 * @brief C99 public-header compatibility test.
 * @details Verifies that all public headers parse under C99 and that public
 * symbols link correctly. This test has no runtime behavior.
 */

#include <gt9271/ctp.h>
#include <gt9271/ctp_default_config.h>
#include <gt9271/ctp_defs.h>
#include <gt9271/ctp_platform.h>
#include <gt9271/ctp_types.h>
#include <gt9271/ctp_version.h>
#include <stddef.h>

/*
 * Force complete-type checks without instantiating structs containing const
 * members
 */
static void ctp_c99_type_checks(void) {
  (void)sizeof(ctp_device_t);
  (void)sizeof(ctp_config_t);
  (void)sizeof(ctp_platform_interface_t);
  (void)sizeof(ctp_touch_filter_t);
  (void)sizeof(ctp_touch_t);
  (void)sizeof(ctp_touch_list_t);
  (void)sizeof(ctp_error_t);
  (void)sizeof(ctp_event_t);
}

/*
 * Force function prototype resolution. If a public prototype changes or a
 * header becomes invalid, this fails to compile.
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
 * Force external data linkage. Done inside a function because
 * g_ctp_default_config_len is a runtime variable and cannot initialize
 * a file-scope static in C.
 */
static void ctp_c99_symbol_checks(void) {
  const uint_least8_t* const config_array = g_ctp_default_config;
  const uint16_t config_length = g_ctp_default_config_len;

  (void)config_array;
  (void)config_length;
}

/*
 * Macro usability in contexts requiring integer constant expressions.
 */
enum {
  g_enum_config_len = CTP_CONFIG_REQUIRED_LEN,
  g_enum_max_touch_data_bytes = CTP_MAX_TOUCH_DATA_BYTES
};

static uint_least8_t g_rx_buf[CTP_MAX_TOUCH_POINTS * CTP_BYTES_PER_TOUCH];

int main(void) {
  ctp_c99_type_checks();
  ctp_c99_symbol_checks();

  (void)g_fn_initialize;
  (void)g_fn_check_for_change;
  (void)g_fn_get_next_event;
  (void)g_fn_clear_all_events;
  (void)g_fn_esd_refresh;
  (void)g_enum_config_len;
  (void)g_enum_max_touch_data_bytes;
  (void)g_rx_buf;

  return 0;
}
