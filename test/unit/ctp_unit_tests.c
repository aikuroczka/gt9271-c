/**
 * @file ctp_unit_tests.c
 * @brief Host-side unit tests for the GT9271 driver using a mock PAL.
 */

#include <gt9271/ctp.h>
#include <gt9271/ctp_defs.h>
#include <gt9271/ctp_platform.h>
#include <gt9271/ctp_types.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "test_config.h"

/* -------------------------------------------------------------------------
 * Minimal test harness
 * ------------------------------------------------------------------------- */

static uint_least16_t g_test_failures = 0;

#define TEST_ASSERT(expr)                                    \
  do {                                                       \
    if (!(expr)) {                                           \
      printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #expr); \
      g_test_failures++;                                     \
    }                                                        \
  } while (0)

#define TEST_ASSERT_EQ(actual, expected)                                  \
  do {                                                                    \
    const int_least32_t a_ = (int_least32_t)(actual);                     \
    const int_least32_t e_ = (int_least32_t)(expected);                   \
    if (a_ != e_) {                                                       \
      printf("FAIL %s:%d: %s == %ld, expected %ld\n", __FILE__, __LINE__, \
             #actual, (long)a_, (long)e_);                                \
      g_test_failures++;                                                  \
    }                                                                     \
  } while (0)

/* -------------------------------------------------------------------------
 * Mock register constants
 * ------------------------------------------------------------------------- */

#define MOCK_REG_ESD_CHECK (0x8041U)
#define MOCK_REG_CONFIG_DATA (0x8047U)
#define MOCK_REG_CONFIG_FRESH (0x8100U)
#define MOCK_REG_PRODUCT_ID (0x8140U)
#define MOCK_REG_FW_VERSION (0x8144U)
#define MOCK_REG_X_CORD_RES (0x8146U)
#define MOCK_REG_Y_CORD_RES (0x8148U)
#define MOCK_REG_VENDOR_ID (0x814AU)
#define MOCK_REG_STATUS (0x814EU)
#define MOCK_REG_TOUCH_DATA (0x814FU)

#define MOCK_STATUS_DATA_FLAG (0x80U)
#define MOCK_STATUS_LARGE_FLAG (0x40U)
#define MOCK_STATUS_TOUCH_MASK (0x0FU)
#define MOCK_ESD_VALUE (0xAAU)

/* -------------------------------------------------------------------------
 * Mock state
 * ------------------------------------------------------------------------- */

static uint_least8_t g_mock_config[CTP_CONFIG_REQUIRED_LEN];
static uint_least8_t g_mock_status = 0;
static uint_least8_t g_mock_esd_value = 0;
static uint_least8_t g_mock_touch_data[CTP_MAX_TOUCH_DATA_BYTES];
static uint_least8_t g_mock_i2c_fail_next = 0;

static uint_least8_t g_mock_product_id[4] = {'G', 'T', '9', '1'};
static uint_least8_t g_mock_vendor_id = 0x01U;

static uint16_t g_mock_width = 800;
static uint16_t g_mock_height = 480;

static bool g_mock_reset_level = true;
static bool g_mock_int_level = false;

static uint_least16_t g_mock_delay_usec_total = 0;

static uint16_t mock_reg_addr(const uint_least8_t* const reg_buf) {
  return (uint16_t)(((uint16_t)reg_buf[0] << 8) | (uint16_t)reg_buf[1]);
}

/* -------------------------------------------------------------------------
 * Mock PAL callbacks
 * ------------------------------------------------------------------------- */

static void mock_gpio_set_input(const uint16_t pin) { (void)pin; }

static void mock_gpio_set_output(const uint16_t pin) { (void)pin; }

static void mock_gpio_write(const uint16_t pin, const bool state) {
  if (pin == 0) {
    g_mock_reset_level = state;
  } else {
    g_mock_int_level = state;
  }
}

static void mock_delay_usec(const uint32_t usec) {
  g_mock_delay_usec_total = (uint_least16_t)(g_mock_delay_usec_total + usec);
}

static bool mock_i2c_write(const uint_least8_t addr,
                           const uint_least8_t* const reg_buf,
                           const uint_least8_t reg_buf_len,
                           const uint_least8_t* const data_buf,
                           const uint_least8_t data_buf_len) {
  uint16_t reg;
  uint16_t i;

  (void)addr;
  (void)reg_buf_len;

  if (g_mock_i2c_fail_next > 0) {
    g_mock_i2c_fail_next--;
    return false;
  }

  reg = mock_reg_addr(reg_buf);

  if ((reg >= MOCK_REG_CONFIG_DATA) && (reg <= MOCK_REG_CONFIG_FRESH)) {
    const uint16_t offset = (uint16_t)(reg - MOCK_REG_CONFIG_DATA);

    for (i = 0; i < (uint16_t)data_buf_len; i++) {
      if ((offset + i) < CTP_CONFIG_REQUIRED_LEN) {
        g_mock_config[offset + i] = data_buf[i];
      }
    }

    return true;
  }

  if (reg == MOCK_REG_STATUS) {
    g_mock_status = 0;
    return true;
  }

  if (reg == MOCK_REG_ESD_CHECK) {
    g_mock_esd_value = data_buf[0];
    return true;
  }

  return true;
}

static bool mock_i2c_read(const uint_least8_t addr,
                          const uint_least8_t* const reg_buf,
                          const uint_least8_t reg_buf_len,
                          uint_least8_t* const rx_buf,
                          const uint_least8_t rx_len) {
  uint16_t reg;
  uint16_t i;

  (void)addr;
  (void)reg_buf_len;

  if (g_mock_i2c_fail_next > 0) {
    g_mock_i2c_fail_next--;
    return false;
  }

  reg = mock_reg_addr(reg_buf);

  if ((reg >= MOCK_REG_CONFIG_DATA) && (reg <= MOCK_REG_CONFIG_FRESH)) {
    const uint16_t offset = (uint16_t)(reg - MOCK_REG_CONFIG_DATA);

    for (i = 0; i < (uint16_t)rx_len; i++) {
      rx_buf[i] = g_mock_config[offset + i];
    }

    return true;
  }

  if (reg == MOCK_REG_STATUS) {
    rx_buf[0] = g_mock_status;
    return true;
  }

  if (reg == MOCK_REG_ESD_CHECK) {
    rx_buf[0] = g_mock_esd_value;
    return true;
  }

  if ((reg >= MOCK_REG_TOUCH_DATA) &&
      (reg < (MOCK_REG_TOUCH_DATA + CTP_MAX_TOUCH_DATA_BYTES))) {
    const uint16_t offset = (uint16_t)(reg - MOCK_REG_TOUCH_DATA);

    for (i = 0; i < (uint16_t)rx_len; i++) {
      rx_buf[i] = g_mock_touch_data[offset + i];
    }

    return true;
  }

  if ((reg == MOCK_REG_X_CORD_RES) || (reg == (MOCK_REG_X_CORD_RES + 1U))) {
    rx_buf[0] = (uint_least8_t)(g_mock_width & 0xFFU);
    if (rx_len > 1) {
      rx_buf[1] = (uint_least8_t)((g_mock_width >> 8) & 0xFFU);
    }
    return true;
  }

  if ((reg == MOCK_REG_Y_CORD_RES) || (reg == (MOCK_REG_Y_CORD_RES + 1U))) {
    rx_buf[0] = (uint_least8_t)(g_mock_height & 0xFFU);
    if (rx_len > 1) {
      rx_buf[1] = (uint_least8_t)((g_mock_height >> 8) & 0xFFU);
    }
    return true;
  }

  if (reg == MOCK_REG_FW_VERSION) {
    rx_buf[0] = 0x01;
    if (rx_len > 1) {
      rx_buf[1] = 0x02;
    }
    return true;
  }

  if (reg == MOCK_REG_PRODUCT_ID) {
    for (i = 0; i < (uint16_t)rx_len; i++) {
      rx_buf[i] = (i < 4U) ? g_mock_product_id[i] : 0U;
    }
    return true;
  }

  if (reg == MOCK_REG_VENDOR_ID) {
    rx_buf[0] = g_mock_vendor_id;
    return true;
  }

  for (i = 0; i < (uint16_t)rx_len; i++) {
    rx_buf[i] = 0;
  }

  return true;
}

/* -------------------------------------------------------------------------
 * Test helpers
 * ------------------------------------------------------------------------- */

static void mock_reset(void) {
  memset(g_mock_config, 0, sizeof(g_mock_config));
  memset(g_mock_touch_data, 0, sizeof(g_mock_touch_data));

  g_mock_status = 0;
  g_mock_esd_value = 0;
  g_mock_i2c_fail_next = 0;
  g_mock_width = 800;
  g_mock_height = 480;
  g_mock_reset_level = true;
  g_mock_int_level = false;
  g_mock_delay_usec_total = 0;

  g_mock_product_id[0] = 'G';
  g_mock_product_id[1] = 'T';
  g_mock_product_id[2] = '9';
  g_mock_product_id[3] = '1';
  g_mock_vendor_id = 0x01U;
}

static void mock_set_touch_record(const uint_least8_t index,
                                  const uint_least8_t track_id,
                                  const uint16_t x, const uint16_t y,
                                  const uint16_t size) {
  uint_least8_t* const rec = &g_mock_touch_data[index * CTP_BYTES_PER_TOUCH];

  rec[0] = track_id;
  rec[1] = (uint_least8_t)(x & 0xFFU);
  rec[2] = (uint_least8_t)((x >> 8) & 0xFFU);
  rec[3] = (uint_least8_t)(y & 0xFFU);
  rec[4] = (uint_least8_t)((y >> 8) & 0xFFU);
  rec[5] = (uint_least8_t)(size & 0xFFU);
  rec[6] = (uint_least8_t)((size >> 8) & 0xFFU);
  rec[7] = 0;
}

static void mock_set_status(const uint_least8_t touch_count) {
  g_mock_status = (uint_least8_t)(MOCK_STATUS_DATA_FLAG |
                                  (touch_count & MOCK_STATUS_TOUCH_MASK));
}

/*
 * ctp_platform_interface_t and ctp_config_t have const members, so they must
 * be constructed with designated initializers at declaration time. Declaring
 * then assigning is a compile error.
 */
static ctp_platform_interface_t mock_make_platform(void) {
  return (ctp_platform_interface_t){.gpio_set_input = mock_gpio_set_input,
                                    .gpio_set_output = mock_gpio_set_output,
                                    .i2c_write = mock_i2c_write,
                                    .i2c_read = mock_i2c_read,
                                    .gpio_write = mock_gpio_write,
                                    .delay_usec = mock_delay_usec,
                                    .pin_reset = 0,
                                    .pin_int = 1};
}

/*
 * config_array: if NULL and skip_config_write is false, uses the default
 * manufacturer config. Pass a non-NULL pointer to test custom (e.g. corrupt)
 * config blobs.
 */
static ctp_config_t mock_make_config(const ctp_platform_interface_t* const plat,
                                     const uint_least8_t* const config_array,
                                     const bool skip_config_write,
                                     const ctp_touch_filter_t* const filter) {
  const uint_least8_t* arr = config_array;
  uint_least8_t len = 0;

  if (skip_config_write == false) {
    if (arr == NULL) {
      arr = g_ctp_test_config;
    }

    len = CTP_TEST_CONFIG_LENGTH;
  }

  return (ctp_config_t){.plat = plat,
                        .filter = filter,
                        .config_array = arr,
                        .config_array_length = len,
                        .default_max_touch_points = CTP_MAX_TOUCH_POINTS,
                        .use_alt_i2c_addr = false,
                        .skip_config_write = skip_config_write};
}

/* -------------------------------------------------------------------------
 * Tests
 * ------------------------------------------------------------------------- */

static void test_initialize_skip_config(void) {
  const ctp_platform_interface_t plat = mock_make_platform();
  const ctp_config_t config = mock_make_config(&plat, NULL, true, NULL);
  ctp_device_t dev;
  ctp_error_t err;

  mock_reset();
  memset(&dev, 0, sizeof(dev));

  err = ctp_initialize(&dev, &config);

  TEST_ASSERT_EQ(err, CTP_ERROR_NONE);
  TEST_ASSERT_EQ(dev.width, 800);
  TEST_ASSERT_EQ(dev.height, 480);
}

static void test_initialize_with_config(void) {
  const ctp_platform_interface_t plat = mock_make_platform();
  const ctp_config_t config = mock_make_config(&plat, NULL, false, NULL);
  ctp_device_t dev;
  ctp_error_t err;

  mock_reset();
  memset(&dev, 0, sizeof(dev));

  err = ctp_initialize(&dev, &config);

  TEST_ASSERT_EQ(err, CTP_ERROR_NONE);
  TEST_ASSERT(g_mock_config[1] == g_ctp_test_config[1]);
  TEST_ASSERT(g_mock_config[184] == g_ctp_test_config[184]);
}

static void test_bad_config_crc(void) {
  static uint_least8_t bad_config[CTP_CONFIG_REQUIRED_LEN];
  const ctp_platform_interface_t plat = mock_make_platform();
  const ctp_config_t config = mock_make_config(&plat, bad_config, false, NULL);
  ctp_device_t dev;
  ctp_error_t err;

  mock_reset();
  memcpy(bad_config, g_ctp_test_config, sizeof(bad_config));
  bad_config[1] ^= 0xFFU;

  memset(&dev, 0, sizeof(dev));

  err = ctp_initialize(&dev, &config);

  TEST_ASSERT_EQ(err, CTP_ERROR_CONFIG_INVALID);
}

static void test_touch_start_move_release(void) {
  const ctp_platform_interface_t plat = mock_make_platform();
  const ctp_config_t config = mock_make_config(&plat, NULL, true, NULL);
  ctp_device_t dev;
  ctp_touch_t pt;
  ctp_error_t err;
  bool changed = false;

  mock_reset();
  memset(&dev, 0, sizeof(dev));

  err = ctp_initialize(&dev, &config);
  TEST_ASSERT_EQ(err, CTP_ERROR_NONE);

  /* START */
  mock_set_touch_record(0, 0, 100, 200, 30);
  mock_set_status(1);

  err = ctp_check_for_change(&dev, &changed);
  TEST_ASSERT_EQ(err, CTP_ERROR_NONE);
  TEST_ASSERT(changed == true);
  TEST_ASSERT_EQ(ctp_get_touch_count(&dev), 1);

  TEST_ASSERT(ctp_get_next_event(&dev, &pt) == true);
  TEST_ASSERT_EQ(pt.event, CTP_EVENT_START);
  TEST_ASSERT_EQ(pt.x, 100);
  TEST_ASSERT_EQ(pt.y, 200);
  TEST_ASSERT_EQ(pt.size, 30);
  TEST_ASSERT(pt.is_touched == true);
  TEST_ASSERT(ctp_get_next_event(&dev, &pt) == false);

  /* MOVE */
  mock_set_touch_record(0, 0, 120, 200, 30);
  mock_set_status(1);

  err = ctp_check_for_change(&dev, &changed);
  TEST_ASSERT_EQ(err, CTP_ERROR_NONE);
  TEST_ASSERT(changed == true);

  TEST_ASSERT(ctp_get_next_event(&dev, &pt) == true);
  TEST_ASSERT_EQ(pt.event, CTP_EVENT_MOVE);
  TEST_ASSERT_EQ(pt.x, 120);
  TEST_ASSERT(ctp_get_next_event(&dev, &pt) == false);

  /* RELEASE */
  mock_set_status(0);

  err = ctp_check_for_change(&dev, &changed);
  TEST_ASSERT_EQ(err, CTP_ERROR_NONE);
  TEST_ASSERT(changed == true);
  TEST_ASSERT_EQ(ctp_get_touch_count(&dev), 0);

  TEST_ASSERT(ctp_get_next_event(&dev, &pt) == true);
  TEST_ASSERT_EQ(pt.event, CTP_EVENT_RELEASE);
  TEST_ASSERT(ctp_get_next_event(&dev, &pt) == false);
}

static void test_pending_events_block_check(void) {
  const ctp_platform_interface_t plat = mock_make_platform();
  const ctp_config_t config = mock_make_config(&plat, NULL, true, NULL);
  ctp_device_t dev;
  ctp_error_t err;
  bool changed = false;

  mock_reset();
  memset(&dev, 0, sizeof(dev));

  err = ctp_initialize(&dev, &config);
  TEST_ASSERT_EQ(err, CTP_ERROR_NONE);

  mock_set_touch_record(0, 0, 100, 200, 30);
  mock_set_status(1);

  err = ctp_check_for_change(&dev, &changed);
  TEST_ASSERT_EQ(err, CTP_ERROR_NONE);
  TEST_ASSERT(changed == true);

  /* Do not drain events. Next check must fail. */
  err = ctp_check_for_change(&dev, &changed);
  TEST_ASSERT_EQ(err, CTP_ERROR_EVENTS_PENDING);

  err = ctp_clear_all_events(&dev);
  TEST_ASSERT_EQ(err, CTP_ERROR_NONE);

  /* Now check should be allowed again. */
  err = ctp_check_for_change(&dev, &changed);
  TEST_ASSERT_EQ(err, CTP_ERROR_NONE);
}

static void test_invalid_touch_not_counted(void) {
  const ctp_platform_interface_t plat = mock_make_platform();
  const ctp_config_t config = mock_make_config(&plat, NULL, true, NULL);
  ctp_device_t dev;
  ctp_error_t err;
  bool changed = true;

  mock_reset();
  memset(&dev, 0, sizeof(dev));

  err = ctp_initialize(&dev, &config);
  TEST_ASSERT_EQ(err, CTP_ERROR_NONE);

  /* Size below default minimum should be rejected. */
  mock_set_touch_record(0, 0, 100, 200, 1);
  mock_set_status(1);

  err = ctp_check_for_change(&dev, &changed);
  TEST_ASSERT_EQ(err, CTP_ERROR_NONE);
  TEST_ASSERT(changed == false);
  TEST_ASSERT_EQ(ctp_get_touch_count(&dev), 0);
}

static void test_esd_refresh(void) {
  const ctp_platform_interface_t plat = mock_make_platform();
  const ctp_config_t config = mock_make_config(&plat, NULL, true, NULL);
  ctp_device_t dev;
  ctp_error_t err;

  mock_reset();
  memset(&dev, 0, sizeof(dev));

  err = ctp_initialize(&dev, &config);
  TEST_ASSERT_EQ(err, CTP_ERROR_NONE);

  err = ctp_esd_refresh(&dev);
  TEST_ASSERT_EQ(err, CTP_ERROR_NONE);
  TEST_ASSERT_EQ(g_mock_esd_value, MOCK_ESD_VALUE);
}

static void test_sleep_state_machine(void) {
  const ctp_platform_interface_t plat = mock_make_platform();
  const ctp_config_t config = mock_make_config(&plat, NULL, true, NULL);
  ctp_device_t dev;
  ctp_error_t err;
  bool changed = false;

  mock_reset();
  memset(&dev, 0, sizeof(dev));

  err = ctp_initialize(&dev, &config);
  TEST_ASSERT_EQ(err, CTP_ERROR_NONE);

  err = ctp_enter_sleep(&dev);
  TEST_ASSERT_EQ(err, CTP_ERROR_NONE);

  err = ctp_check_for_change(&dev, &changed);
  TEST_ASSERT_EQ(err, CTP_ERROR_IS_ASLEEP);

  err = ctp_exit_sleep(&dev);
  TEST_ASSERT_EQ(err, CTP_ERROR_NONE);

  err = ctp_check_for_change(&dev, &changed);
  TEST_ASSERT_EQ(err, CTP_ERROR_NONE);
}

/* -------------------------------------------------------------------------
 * Filter tests
 * ------------------------------------------------------------------------- */

/**
 * @brief max_touch_size = 0 must disable the filter, not reject everything.
 * @details Regression test: a naive `size > max` check rejects all touches
 * when max is zero.
 */
static void test_filter_disabled_max_size(void) {
  const ctp_touch_filter_t filter = {.max_touch_size = 0, /* disabled */
                                     .min_touch_size = 0, /* disabled */
                                     .touch_movement_threshold = 0,
                                     .size_change_threshold = 0,
                                     .allow_origin_touches = false,
                                     .allow_exceed_bounds_touches = false};

  const ctp_platform_interface_t plat = mock_make_platform();
  const ctp_config_t config = mock_make_config(&plat, NULL, true, &filter);
  ctp_device_t dev;
  ctp_error_t err;
  bool changed = true;

  mock_reset();
  memset(&dev, 0, sizeof(dev));

  err = ctp_initialize(&dev, &config);
  TEST_ASSERT_EQ(err, CTP_ERROR_NONE);

  /* Size 500 exceeds the default max (100) but the filter is disabled. */
  mock_set_touch_record(0, 0, 100, 200, 500);
  mock_set_status(1);

  err = ctp_check_for_change(&dev, &changed);
  TEST_ASSERT_EQ(err, CTP_ERROR_NONE);
  TEST_ASSERT(changed == true);
  TEST_ASSERT_EQ(ctp_get_touch_count(&dev), 1);
}

/**
 * @brief allow_origin_touches = true accepts (0,0) coordinates.
 */
static void test_filter_allow_origin_touches(void) {
  const ctp_touch_filter_t filter = {
      .max_touch_size = 100,
      .min_touch_size = 5,
      .touch_movement_threshold = 5,
      .size_change_threshold = 3,
      .allow_origin_touches = true, /* accept (0,0) */
      .allow_exceed_bounds_touches = false};

  const ctp_platform_interface_t plat = mock_make_platform();
  const ctp_config_t config = mock_make_config(&plat, NULL, true, &filter);
  ctp_device_t dev;
  ctp_error_t err;
  bool changed = true;

  mock_reset();
  memset(&dev, 0, sizeof(dev));

  err = ctp_initialize(&dev, &config);
  TEST_ASSERT_EQ(err, CTP_ERROR_NONE);

  mock_set_touch_record(0, 0, 0, 0, 30);
  mock_set_status(1);

  err = ctp_check_for_change(&dev, &changed);
  TEST_ASSERT_EQ(err, CTP_ERROR_NONE);
  TEST_ASSERT(changed == true);
  TEST_ASSERT_EQ(ctp_get_touch_count(&dev), 1);
}

/**
 * @brief Origin filter rejects (0,0) when allow_origin_touches is false.
 */
static void test_filter_reject_origin_touches(void) {
  const ctp_platform_interface_t plat = mock_make_platform();
  const ctp_config_t config = mock_make_config(&plat, NULL, true, NULL);
  ctp_device_t dev;
  ctp_error_t err;
  bool changed = true;

  mock_reset();
  memset(&dev, 0, sizeof(dev));

  err = ctp_initialize(&dev, &config);
  TEST_ASSERT_EQ(err, CTP_ERROR_NONE);

  mock_set_touch_record(0, 0, 0, 0, 30);
  mock_set_status(1);

  err = ctp_check_for_change(&dev, &changed);
  TEST_ASSERT_EQ(err, CTP_ERROR_NONE);
  TEST_ASSERT(changed == false);
  TEST_ASSERT_EQ(ctp_get_touch_count(&dev), 0);
}

/**
 * @brief allow_exceed_bounds_touches = true accepts out-of-range coordinates.
 */
static void test_filter_allow_exceed_bounds(void) {
  const ctp_touch_filter_t filter = {
      .max_touch_size = 100,
      .min_touch_size = 5,
      .touch_movement_threshold = 5,
      .size_change_threshold = 3,
      .allow_origin_touches = false,
      .allow_exceed_bounds_touches = true /* accept out-of-bounds */
  };

  const ctp_platform_interface_t plat = mock_make_platform();
  const ctp_config_t config = mock_make_config(&plat, NULL, true, &filter);
  ctp_device_t dev;
  ctp_error_t err;
  bool changed = true;

  mock_reset();
  memset(&dev, 0, sizeof(dev));

  err = ctp_initialize(&dev, &config);
  TEST_ASSERT_EQ(err, CTP_ERROR_NONE);

  /* x = 900 exceeds the mock panel width of 800. */
  mock_set_touch_record(0, 0, 900, 200, 30);
  mock_set_status(1);

  err = ctp_check_for_change(&dev, &changed);
  TEST_ASSERT_EQ(err, CTP_ERROR_NONE);
  TEST_ASSERT(changed == true);
  TEST_ASSERT_EQ(ctp_get_touch_count(&dev), 1);
}

/**
 * @brief Out-of-bounds coordinates rejected when the flag is false.
 */
static void test_filter_reject_exceed_bounds(void) {
  const ctp_platform_interface_t plat = mock_make_platform();
  const ctp_config_t config = mock_make_config(&plat, NULL, true, NULL);
  ctp_device_t dev;
  ctp_error_t err;
  bool changed = true;

  mock_reset();
  memset(&dev, 0, sizeof(dev));

  err = ctp_initialize(&dev, &config);
  TEST_ASSERT_EQ(err, CTP_ERROR_NONE);

  mock_set_touch_record(0, 0, 900, 200, 30);
  mock_set_status(1);

  err = ctp_check_for_change(&dev, &changed);
  TEST_ASSERT_EQ(err, CTP_ERROR_NONE);
  TEST_ASSERT(changed == false);
  TEST_ASSERT_EQ(ctp_get_touch_count(&dev), 0);
}

/**
 * @brief Size change within the deadband does not generate a MOVE event.
 * @details Movement is below the movement threshold, so only the size
 * deadband can suppress the event.
 */
static void test_filter_size_deadband_suppresses(void) {
  const ctp_touch_filter_t filter = {
      .max_touch_size = 1000,
      .min_touch_size = 5,
      .touch_movement_threshold = 20, /* large movement deadband */
      .size_change_threshold = 10,    /* size change must exceed this */
      .allow_origin_touches = false,
      .allow_exceed_bounds_touches = false};

  const ctp_platform_interface_t plat = mock_make_platform();
  const ctp_config_t config = mock_make_config(&plat, NULL, true, &filter);
  ctp_device_t dev;
  ctp_touch_t pt;
  ctp_error_t err;
  bool changed = true;

  mock_reset();
  memset(&dev, 0, sizeof(dev));

  err = ctp_initialize(&dev, &config);
  TEST_ASSERT_EQ(err, CTP_ERROR_NONE);

  /* Initial touch. */
  mock_set_touch_record(0, 0, 100, 200, 30);
  mock_set_status(1);

  err = ctp_check_for_change(&dev, &changed);
  TEST_ASSERT_EQ(err, CTP_ERROR_NONE);
  TEST_ASSERT(changed == true);

  while (ctp_get_next_event(&dev, &pt) == true) {
    /* drain */
  }

  /* x moved 5px (below threshold 20), size changed by 5 (below threshold 10).
   * No event should be generated. */
  mock_set_touch_record(0, 0, 105, 200, 35);
  mock_set_status(1);

  err = ctp_check_for_change(&dev, &changed);
  TEST_ASSERT_EQ(err, CTP_ERROR_NONE);
  TEST_ASSERT(changed == false);
}

/**
 * @brief Size change exceeding the deadband generates a MOVE event.
 */
static void test_filter_size_deadband_fires(void) {
  const ctp_touch_filter_t filter = {
      .max_touch_size = 1000,
      .min_touch_size = 5,
      .touch_movement_threshold = 20, /* movement stays within deadband */
      .size_change_threshold = 3,     /* size change exceeds this */
      .allow_origin_touches = false,
      .allow_exceed_bounds_touches = false};

  const ctp_platform_interface_t plat = mock_make_platform();
  const ctp_config_t config = mock_make_config(&plat, NULL, true, &filter);
  ctp_device_t dev;
  ctp_touch_t pt;
  ctp_error_t err;
  bool changed = true;

  mock_reset();
  memset(&dev, 0, sizeof(dev));

  err = ctp_initialize(&dev, &config);
  TEST_ASSERT_EQ(err, CTP_ERROR_NONE);

  mock_set_touch_record(0, 0, 100, 200, 30);
  mock_set_status(1);

  err = ctp_check_for_change(&dev, &changed);
  TEST_ASSERT_EQ(err, CTP_ERROR_NONE);
  TEST_ASSERT(changed == true);

  while (ctp_get_next_event(&dev, &pt) == true) {
    /* drain */
  }

  /* x moved 5px (within deadband 20), size changed by 10 (exceeds 3).
   * A MOVE event should be generated. */
  mock_set_touch_record(0, 0, 105, 200, 40);
  mock_set_status(1);

  err = ctp_check_for_change(&dev, &changed);
  TEST_ASSERT_EQ(err, CTP_ERROR_NONE);
  TEST_ASSERT(changed == true);

  TEST_ASSERT(ctp_get_next_event(&dev, &pt) == true);
  TEST_ASSERT_EQ(pt.event, CTP_EVENT_MOVE);
  TEST_ASSERT_EQ(pt.size, 40);
}

/* -------------------------------------------------------------------------
 * Device information tests
 * ------------------------------------------------------------------------- */

/**
 * @brief Reads the 4-byte ASCII product ID.
 */
static void test_get_product_id(void) {
  const ctp_platform_interface_t plat = mock_make_platform();
  const ctp_config_t config = mock_make_config(&plat, NULL, true, NULL);
  ctp_device_t dev;
  ctp_error_t err;
  uint_least8_t buf[4] = {0};

  mock_reset();
  memset(&dev, 0, sizeof(dev));

  err = ctp_initialize(&dev, &config);
  TEST_ASSERT_EQ(err, CTP_ERROR_NONE);

  err = ctp_get_product_id(&dev, buf, 4);
  TEST_ASSERT_EQ(err, CTP_ERROR_NONE);
  TEST_ASSERT(buf[0] == 'G');
  TEST_ASSERT(buf[1] == 'T');
  TEST_ASSERT(buf[2] == '9');
  TEST_ASSERT(buf[3] == '1');
}

/**
 * @brief Rejects a buffer smaller than the product ID.
 */
static void test_get_product_id_buffer_too_small(void) {
  const ctp_platform_interface_t plat = mock_make_platform();
  const ctp_config_t config = mock_make_config(&plat, NULL, true, NULL);
  ctp_device_t dev;
  ctp_error_t err;
  uint_least8_t buf[3] = {0};

  mock_reset();
  memset(&dev, 0, sizeof(dev));

  err = ctp_initialize(&dev, &config);
  TEST_ASSERT_EQ(err, CTP_ERROR_NONE);

  err = ctp_get_product_id(&dev, buf, 3);
  TEST_ASSERT_EQ(err, CTP_ERROR_BUF_LEN_TOO_SMALL);
}

/**
 * @brief Reads the 16-bit firmware version.
 * @details Mock returns bytes 0x01, 0x02 which assemble to 0x0201 (LSB first).
 */
static void test_get_firmware_version(void) {
  const ctp_platform_interface_t plat = mock_make_platform();
  const ctp_config_t config = mock_make_config(&plat, NULL, true, NULL);
  ctp_device_t dev;
  ctp_error_t err;
  uint16_t version = 0;

  mock_reset();
  memset(&dev, 0, sizeof(dev));

  err = ctp_initialize(&dev, &config);
  TEST_ASSERT_EQ(err, CTP_ERROR_NONE);

  err = ctp_get_firmware_version(&dev, &version);
  TEST_ASSERT_EQ(err, CTP_ERROR_NONE);
  TEST_ASSERT_EQ(version, 0x0201U);
}

/**
 * @brief Reads the 8-bit vendor ID.
 */
static void test_get_vendor_id(void) {
  const ctp_platform_interface_t plat = mock_make_platform();
  const ctp_config_t config = mock_make_config(&plat, NULL, true, NULL);
  ctp_device_t dev;
  ctp_error_t err;
  uint_least8_t vendor_id = 0;

  mock_reset();
  memset(&dev, 0, sizeof(dev));

  err = ctp_initialize(&dev, &config);
  TEST_ASSERT_EQ(err, CTP_ERROR_NONE);

  err = ctp_get_vendor_id(&dev, &vendor_id);
  TEST_ASSERT_EQ(err, CTP_ERROR_NONE);
  TEST_ASSERT_EQ(vendor_id, 0x01U);

  /* Change the mock value and re-read to confirm it is not cached */
  g_mock_vendor_id = 0x42U;

  err = ctp_get_vendor_id(&dev, &vendor_id);
  TEST_ASSERT_EQ(err, CTP_ERROR_NONE);
  TEST_ASSERT_EQ(vendor_id, 0x42U);
}

/* -------------------------------------------------------------------------
 * Status flag tests
 * ------------------------------------------------------------------------- */

/**
 * @brief large_detect reflects status register bit 6.
 */
static void test_large_detect_flag(void) {
  const ctp_platform_interface_t plat = mock_make_platform();
  const ctp_config_t config = mock_make_config(&plat, NULL, true, NULL);
  ctp_device_t dev;
  ctp_touch_t pt;
  ctp_error_t err;
  bool changed = true;

  mock_reset();
  memset(&dev, 0, sizeof(dev));

  err = ctp_initialize(&dev, &config);
  TEST_ASSERT_EQ(err, CTP_ERROR_NONE);

  /* Touch with bit 6 set */
  mock_set_touch_record(0, 0, 100, 200, 30);
  g_mock_status =
      (uint_least8_t)(MOCK_STATUS_DATA_FLAG | MOCK_STATUS_LARGE_FLAG | 1U);

  err = ctp_check_for_change(&dev, &changed);
  TEST_ASSERT_EQ(err, CTP_ERROR_NONE);
  TEST_ASSERT(dev.touch_list.large_detect == 1U);

  /* Drain, then poll with bit 6 clear */
  while (ctp_get_next_event(&dev, &pt)) {
    continue;
  }

  mock_set_touch_record(0, 0, 100, 200, 30);
  mock_set_status(1);

  err = ctp_check_for_change(&dev, &changed);
  TEST_ASSERT_EQ(err, CTP_ERROR_NONE);
  TEST_ASSERT(dev.touch_list.large_detect == 0U);
}

/* -------------------------------------------------------------------------
 * Sleep regression tests
 * ------------------------------------------------------------------------- */

/**
 * @brief Regression: ctp_exit_sleep must clear the pending-events flag.
 * @details Without the fix, entering sleep with unconsumed events leaves
 * are_events_pending true, causing the first poll after wake to return
 * CTP_ERROR_EVENTS_PENDING with no actual events present.
 */
static void test_sleep_clears_pending_events(void) {
  const ctp_platform_interface_t plat = mock_make_platform();
  const ctp_config_t config = mock_make_config(&plat, NULL, true, NULL);
  ctp_device_t dev;
  ctp_error_t err;
  bool changed = false;

  mock_reset();
  memset(&dev, 0, sizeof(dev));

  err = ctp_initialize(&dev, &config);
  TEST_ASSERT_EQ(err, CTP_ERROR_NONE);

  /* Generate an event and leave it unconsumed */
  mock_set_touch_record(0, 0, 100, 200, 30);
  mock_set_status(1);

  err = ctp_check_for_change(&dev, &changed);
  TEST_ASSERT_EQ(err, CTP_ERROR_NONE);
  TEST_ASSERT(changed == true);
  TEST_ASSERT(dev.are_events_pending == true);

  /* Sleep and wake with events still pending */
  err = ctp_enter_sleep(&dev);
  TEST_ASSERT_EQ(err, CTP_ERROR_NONE);
  TEST_ASSERT(dev.state == CTP_DEVICE_STATE_ASLEEP);

  err = ctp_exit_sleep(&dev);
  TEST_ASSERT_EQ(err, CTP_ERROR_NONE);

  /* Flags must be cleared and state reset */
  TEST_ASSERT(dev.are_events_pending == false);
  TEST_ASSERT(dev.event_iterator_idx == 0);
  TEST_ASSERT(dev.touch_list.count == 0);
  TEST_ASSERT(dev.state == CTP_DEVICE_STATE_READY);

  /* Poll must succeed, not return EVENTS_PENDING */
  err = ctp_check_for_change(&dev, &changed);
  TEST_ASSERT_EQ(err, CTP_ERROR_NONE);
}

int main(void) {
  test_initialize_skip_config();
  test_initialize_with_config();
  test_bad_config_crc();
  test_touch_start_move_release();
  test_pending_events_block_check();
  test_invalid_touch_not_counted();
  test_esd_refresh();
  test_sleep_state_machine();

  test_filter_disabled_max_size();
  test_filter_allow_origin_touches();
  test_filter_reject_origin_touches();
  test_filter_allow_exceed_bounds();
  test_filter_reject_exceed_bounds();
  test_filter_size_deadband_suppresses();
  test_filter_size_deadband_fires();

  test_get_product_id();
  test_get_product_id_buffer_too_small();
  test_get_firmware_version();
  test_get_vendor_id();
  test_large_detect_flag();
  test_sleep_clears_pending_events();

  if (g_test_failures == 0) {
    printf("All tests passed.\n");
    return 0;
  }

  printf("%u test failures.\n", (unsigned)g_test_failures);
  return 1;
}
