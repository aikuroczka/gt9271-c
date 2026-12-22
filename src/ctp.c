/*
 * Copyright (c) 2026 Adaptive Circuits LLC
 *
 * Licensed under the Apache License, Version 2.0 (the "License");
 * you may not use this file except in compliance with the License.
 * You may obtain a copy of the License at
 *
 *     http://www.apache.org/licenses/LICENSE-2.0
 *
 * Unless required by applicable law or agreed to in writing, software
 * distributed under the License is distributed on an "AS IS" BASIS,
 * WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
 * See the License for the same language governing permissions and
 * limitations under the License.
 */

/**
 * @file ctp.c
 * @brief Core logic implementation for the GT9271 capacitive touch panel
 * driver.
 * @details This file implements the "Logic Layer" of the driver. It is
 * responsible for:
 * 1. Orchestrating the device lifecycle (Initialization, Sleep/Wake).
 * 2. Managing the touch state machine (detecting START, MOVE, and RELEASE
 * events).
 * 3. Implementing an event-driven iterator to provide a clean API for the user.
 */

#include <gt9271/ctp.h>
#include <stddef.h>

#include "include/ctp_hal.h"
#include "include/ctp_registers.h"
#include "include/ctp_touch.h"

typedef enum ctp_state_requirement_t {
  CTP_STATE_REQUIREMENT_ANY_INITIALIZED = 0,
  CTP_STATE_REQUIREMENT_READY,
  CTP_STATE_REQUIREMENT_ASLEEP
} ctp_state_requirement_t;

static ctp_error_t validate_context(const ctp_device_t* const ctp) {
  if (ctp == NULL) {
    return CTP_ERROR_HANDLER_IS_NULL;
  }
  if (ctp->config == NULL) {
    return CTP_ERROR_CONFIG_IS_NULL;
  }
  if (ctp->config->plat == NULL) {
    return CTP_ERROR_PLAT_IS_NULL;
  }
  return CTP_ERROR_NONE;
}

/**
 * @brief Validates device state for public API operations.
 * @details Always requires the device to be initialized. Use validate_context()
 * for internal functions that run during initialization.
 */
static ctp_error_t validate_state(const ctp_device_t* const ctp,
                                  const ctp_state_requirement_t requirement) {
  ctp_error_t err = validate_context(ctp);
  if (err != CTP_ERROR_NONE) {
    return err;
  }

  if (ctp->state == CTP_DEVICE_STATE_UNINITIALIZED) {
    return CTP_ERROR_NOT_INITIALIZED;
  }

  if (requirement == CTP_STATE_REQUIREMENT_READY) {
    if (ctp->state == CTP_DEVICE_STATE_ASLEEP) {
      return CTP_ERROR_IS_ASLEEP;
    }
    if (ctp->state != CTP_DEVICE_STATE_READY) {
      return CTP_ERROR_DEFS_INVALID;
    }
    return CTP_ERROR_NONE;
  }

  if (requirement == CTP_STATE_REQUIREMENT_ASLEEP) {
    if (ctp->state != CTP_DEVICE_STATE_ASLEEP) {
      return CTP_ERROR_IS_NOT_ASLEEP;
    }
    return CTP_ERROR_NONE;
  }

  return CTP_ERROR_DEFS_INVALID;
}

static ctp_error_t validate_plat(const ctp_platform_interface_t* const plat) {
  if ((plat->gpio_set_input == NULL) || (plat->gpio_set_output == NULL) ||
      (plat->i2c_write == NULL) || (plat->i2c_read == NULL) ||
      (plat->gpio_write == NULL) || (plat->delay_usec == NULL)) {
    return CTP_ERROR_PLAT_FUNCTS_NULL;
  }
  if (plat->pin_int == plat->pin_reset) {
    return CTP_ERROR_PLAT_PINS_NOT_UNIQUE;
  }

  return CTP_ERROR_NONE;
}

static void ctp_resolve_filter(ctp_device_t* const ctp,
                               const ctp_touch_filter_t* const filter) {
  if (filter == NULL) {
    ctp->filter.max_touch_size = CTP_DEFAULT_MAX_TOUCH_SIZE;
    ctp->filter.min_touch_size = CTP_DEFAULT_MIN_TOUCH_SIZE;
    ctp->filter.touch_movement_threshold = CTP_DEFAULT_TOUCH_MOVEMENT_THRESHOLD;
    ctp->filter.size_change_threshold = CTP_DEFAULT_SIZE_CHANGE_THRESHOLD;
    ctp->filter.allow_origin_touches = CTP_DEFAULT_ALLOW_ORIGIN_TOUCHES;
    ctp->filter.allow_exceed_bounds_touches = CTP_DEFAULT_ALLOW_EXCEED_BOUNDS;
    return;
  }

  ctp->filter.max_touch_size = filter->max_touch_size;
  ctp->filter.min_touch_size = filter->min_touch_size;
  ctp->filter.touch_movement_threshold = filter->touch_movement_threshold;
  ctp->filter.size_change_threshold = filter->size_change_threshold;
  ctp->filter.allow_origin_touches = filter->allow_origin_touches;
  ctp->filter.allow_exceed_bounds_touches = filter->allow_exceed_bounds_touches;
}

static ctp_error_t ctp_get_x_cord_resolution(const ctp_device_t* const ctp,
                                             uint16_t* const x_cord_res) {
  if ((ctp == NULL) || (x_cord_res == NULL)) {
    return CTP_ERROR_NULL_PTR;
  }
  return (ctp_hal_get_two_byte_reg_data(ctp, CTP_REG_X_CORD_RES, x_cord_res));
}

static ctp_error_t ctp_get_y_cord_resolution(const ctp_device_t* const ctp,
                                             uint16_t* const y_cord_res) {
  if ((ctp == NULL) || (y_cord_res == NULL)) {
    return CTP_ERROR_NULL_PTR;
  }
  return (ctp_hal_get_two_byte_reg_data(ctp, CTP_REG_Y_CORD_RES, y_cord_res));
}

ctp_error_t ctp_get_firmware_version(const ctp_device_t* const ctp,
                                     uint16_t* const firmware_version) {
  ctp_error_t err = validate_state(ctp, CTP_STATE_REQUIREMENT_READY);
  if (err != CTP_ERROR_NONE) {
    return err;
  }
  if (firmware_version == NULL) {
    return CTP_ERROR_NULL_PTR;
  }
  return (
      ctp_hal_get_two_byte_reg_data(ctp, CTP_REG_FW_VERSION, firmware_version));
}

ctp_error_t ctp_get_product_id(const ctp_device_t* const ctp,
                               uint_least8_t* const product_id_buf,
                               uint_least8_t product_id_buf_len) {
  ctp_error_t err = validate_state(ctp, CTP_STATE_REQUIREMENT_READY);
  if (err != CTP_ERROR_NONE) {
    return err;
  }
  if (product_id_buf == NULL) {
    return CTP_ERROR_NULL_PTR;
  }
  if (product_id_buf_len < CTP_REG_PRODUCT_ID_SIZE) {
    return CTP_ERROR_BUF_LEN_TOO_SMALL;
  }

  // product ID is in ASCII format so must use a buffer over uint32_t
  err = ctp_hal_i2c_read_reg(ctp, CTP_REG_PRODUCT_ID, product_id_buf,
                             CTP_REG_PRODUCT_ID_SIZE);
  if (err != CTP_ERROR_NONE) {
    return err;
  }

  return CTP_ERROR_NONE;
}

ctp_error_t ctp_get_vendor_id(const ctp_device_t* const ctp,
                              uint_least8_t* const vendor_id) {
  ctp_error_t err = validate_state(ctp, CTP_STATE_REQUIREMENT_READY);
  if (err != CTP_ERROR_NONE) {
    return err;
  }
  if (vendor_id == NULL) {
    return CTP_ERROR_NULL_PTR;
  }
  err = ctp_hal_i2c_read_reg(ctp, CTP_REG_VENDOR_ID, vendor_id, 1);
  if (err != CTP_ERROR_NONE) {
    return err;
  }

  return CTP_ERROR_NONE;
}

ctp_error_t ctp_set_number_of_touch_points(ctp_device_t* const ctp,
                                           uint_least8_t touch_point_count) {
  if (ctp == NULL) {
    return CTP_ERROR_HANDLER_IS_NULL;
  }
  if (touch_point_count > CTP_MAX_TOUCH_POINTS) {
    return CTP_ERROR_EXCEED_MAX_TOUCH_COUNT;
  }
  if (touch_point_count == 0) {
    return CTP_ERROR_TOUCH_COUNT_ZERO;
  }

  ctp->max_touch_points = touch_point_count;
  return CTP_ERROR_NONE;
}

uint_least8_t ctp_get_set_number_of_touch_points(
    const ctp_device_t* const ctp) {
  ctp_error_t err = validate_state(ctp, CTP_STATE_REQUIREMENT_READY);
  if (err != CTP_ERROR_NONE) {
    return 0;
  }
  return ctp->max_touch_points;
}

uint_least8_t ctp_get_touch_count(const ctp_device_t* const ctp) {
  ctp_error_t err = validate_state(ctp, CTP_STATE_REQUIREMENT_READY);
  if (err != CTP_ERROR_NONE) {
    return 0;
  }

  return ctp->touch_list.count;
}

ctp_error_t ctp_esd_refresh(const ctp_device_t* const ctp) {
  ctp_error_t err = validate_state(ctp, CTP_STATE_REQUIREMENT_READY);
  if (err != CTP_ERROR_NONE) {
    return err;
  }

  uint_least8_t write_value = CTP_ESD_CHECK_VALUE;
  err = ctp_hal_i2c_write_reg(ctp, CTP_REG_ESD_CHECK, &write_value, 1);
  if (err != CTP_ERROR_NONE) {
    return err;
  }
  uint_least8_t read_value = 0;
  err = ctp_hal_i2c_read_reg(ctp, CTP_REG_ESD_CHECK, &read_value, 1);
  if (err != CTP_ERROR_NONE) {
    return err;
  }

  if (write_value != read_value) {
    return CTP_ERROR_ESD_CHECK_FAIL;
  }

  return CTP_ERROR_NONE;
}

static void ctp_clear_touch_event(ctp_touch_t* const touch) {
  if (touch == NULL) {
    return;
  }
  if (touch->event == CTP_EVENT_RELEASE) {
    ctp_touch_clear(touch);
  } else {
    touch->event = CTP_EVENT_NONE;
  }
}

ctp_error_t ctp_clear_all_events(ctp_device_t* const ctp) {
  ctp_error_t err = validate_state(ctp, CTP_STATE_REQUIREMENT_READY);
  if (err != CTP_ERROR_NONE) {
    return err;
  }

  for (uint_least8_t i = 0; i < CTP_MAX_TOUCH_POINTS; i++) {
    ctp_clear_touch_event(&ctp->touch_list.touch[i]);
  }

  ctp->event_iterator_idx = 0;
  ctp->are_events_pending = false;

  return CTP_ERROR_NONE;
}

bool ctp_get_next_event(ctp_device_t* const ctp, ctp_touch_t* const pt) {
  ctp_error_t err = validate_state(ctp, CTP_STATE_REQUIREMENT_READY);
  if ((err != CTP_ERROR_NONE) || (pt == NULL)) {
    return false;
  }

  // Loop through the touch list starting from the last saved index
  for (uint_least8_t i = ctp->event_iterator_idx; i < CTP_MAX_TOUCH_POINTS;
       i++) {
    ctp_touch_t* const slot = &ctp->touch_list.touch[i];

    if (slot->event != CTP_EVENT_NONE) {
      ctp_touch_copy(pt, slot);
      pt->event = slot->event;
      pt->is_touched = slot->is_touched;

      ctp_clear_touch_event(slot);

      ctp->event_iterator_idx = i + 1;
      return true;
    }
  }

  // Reset iterator for the next polling cycle
  ctp->event_iterator_idx = 0;
  ctp->are_events_pending = false;
  return false;
}

ctp_error_t ctp_check_for_change(ctp_device_t* const ctp,
                                 bool* const has_change_occurred) {
  ctp_error_t err = validate_state(ctp, CTP_STATE_REQUIREMENT_READY);
  if (err != CTP_ERROR_NONE) {
    return err;
  }

  if (has_change_occurred == NULL) {
    return CTP_ERROR_NULL_PTR;
  }
  *has_change_occurred = false;

  if (ctp->are_events_pending) {
    return CTP_ERROR_EVENTS_PENDING;
  }

  if (ctp_hal_isr_consume_event(ctp) == false) {
    return CTP_ERROR_NONE;
  }

  bool has_new_data = false;
  bool has_large_detect = false;
  uint_least8_t touch_point_count = 0;
  err = ctp_hal_read_status(ctp, &has_new_data, &touch_point_count,
                            &has_large_detect);
  if ((err != CTP_ERROR_NONE) || (has_new_data == false)) {
    return err;
  }

  if (touch_point_count > CTP_MAX_TOUCH_POINTS) {
    touch_point_count = CTP_MAX_TOUCH_POINTS;
  }

  // device shifts all active touches down the registers block
  // so one only needs to read the first touch_point_count regs
  if (touch_point_count != 0U) {
    err = ctp_hal_i2c_read_reg(
        ctp, CTP_REG_TOUCH_DATA, ctp->rx_buf,
        (uint_least8_t)(touch_point_count * CTP_BYTES_PER_TOUCH));
    if (err != CTP_ERROR_NONE) {
      return err;
    }
  }

  ctp->touch_list.count = 0;
  ctp->touch_list.large_detect = has_large_detect;
  uint_least16_t touch_id_located_record = 0;
  const uint16_t max_x = ctp->width;
  const uint16_t max_y = ctp->height;

  /*
   * ctp->max_touch_points is already validated in
   * ctp_set_number_of_touch_points This checks remains as a defensive layer in
   * the case the user manually adjusted the touch points via the handler
   */
  const uint_least8_t max_touch =
      ((ctp->max_touch_points == 0U) ||
       (ctp->max_touch_points > CTP_MAX_TOUCH_POINTS))
          ? CTP_MAX_TOUCH_POINTS
          : ctp->max_touch_points;

  for (uint_least8_t i = 0; i < touch_point_count; i++) {
    ctp_touch_t pt;
    ctp_hal_parse_data_into_touch(&pt, &ctp->rx_buf[i * CTP_BYTES_PER_TOUCH]);

    uint_least8_t idx = pt.track_id;
    if ((idx >= max_touch) ||
        !ctp_touch_is_valid(&pt, &ctp->filter, max_x, max_y)) {
      continue;
    }
    ctp->touch_list.count++;

    // make note of the track id that was read
    // this will be used later to clear released touches
    touch_id_located_record |= (uint_least16_t)(1UL << idx);
    ctp_touch_t* const slot = &ctp->touch_list.touch[idx];

    if (!slot->is_touched) {
      // New Touch detected
      ctp_touch_copy(slot, &pt);
      slot->is_touched = true;
      slot->event = CTP_EVENT_START;
      *has_change_occurred = true;
    } else if (!ctp_touch_are_equal(slot, &pt, &ctp->filter)) {
      // Existing touch moved or changed
      ctp_touch_copy(slot, &pt);
      slot->event = CTP_EVENT_MOVE;
      *has_change_occurred = true;
    } else {
      // Existing touch within deadband, no event to emit
    }
  }

  for (uint_least8_t i = 0; i < CTP_MAX_TOUCH_POINTS; i++) {
    ctp_touch_t* const slot = &ctp->touch_list.touch[i];
    // If the ID was not found in the current hardware record, it's a release
    if ((slot->is_touched) && ((touch_id_located_record & (1UL << i)) == 0UL)) {
      slot->is_touched = false;
      slot->event = CTP_EVENT_RELEASE;
      *has_change_occurred = true;
    }
  }

  ctp->are_events_pending = *has_change_occurred;

  return CTP_ERROR_NONE;
}

ctp_error_t ctp_enter_sleep(ctp_device_t* const ctp) {
  ctp_error_t err = validate_state(ctp, CTP_STATE_REQUIREMENT_READY);
  if (err != CTP_ERROR_NONE) {
    return err;
  }

  ctp_hal_prepare_for_sleep(ctp->config->plat);
  uint_least8_t write_data = CTP_COMMAND_OFF_SCREEN;
  err = ctp_hal_i2c_write_reg(ctp, CTP_REG_COMMAND, &write_data, 1);
  if (err != CTP_ERROR_NONE) {
    ctp_hal_wake_from_sleep(ctp->config->plat);
    return err;
  }

  ctp->config->plat->gpio_set_input(ctp->config->plat->pin_int);
  ctp->state = CTP_DEVICE_STATE_ASLEEP;
  return CTP_ERROR_NONE;
}

ctp_error_t ctp_exit_sleep(ctp_device_t* const ctp) {
  ctp_error_t err = validate_state(ctp, CTP_STATE_REQUIREMENT_ASLEEP);
  if (err != CTP_ERROR_NONE) {
    return err;
  }

  ctp_hal_wake_from_sleep(ctp->config->plat);

  // clear stale states from previous session
  ctp_touch_list_clear(&ctp->touch_list);
  ctp_hal_isr_sync(ctp);
  ctp->event_iterator_idx = 0;
  ctp->are_events_pending = false;
  ctp->state = CTP_DEVICE_STATE_READY;

  return CTP_ERROR_NONE;
}

ctp_error_t ctp_initialize(ctp_device_t* const ctp,
                           const ctp_config_t* const config) {
  if (ctp == NULL) {
    return CTP_ERROR_HANDLER_IS_NULL;
  }
  ctp->state = CTP_DEVICE_STATE_UNINITIALIZED;

  if (config == NULL) {
    return CTP_ERROR_CONFIG_IS_NULL;
  }
  if (config->plat == NULL) {
    return CTP_ERROR_PLAT_IS_NULL;
  }
  ctp_error_t err = validate_plat(config->plat);
  if (err != CTP_ERROR_NONE) {
    return err;
  }

  // config array is only required if we are not skipping
  if (config->skip_config_write == false) {
    if ((config->config_array == NULL) ||
        (config->config_array_length != CTP_CONFIG_REQUIRED_LEN)) {
      return CTP_ERROR_CONFIG_INVALID;
    }

    if (ctp_hal_is_config_crc_valid(config->config_array) == false) {
      return CTP_ERROR_CONFIG_INVALID;
    }
  }

  err = ctp_set_number_of_touch_points(ctp, config->default_max_touch_points);
  /* Intentionally unguarded: ctp_initialize() calls this before config is
   * assigned, and changing the tracking limit is harmless in any state. */
  if (err != CTP_ERROR_NONE) {
    return err;
  }

  // At this point, config is fully verified
  ctp->config = config;

  ctp_hal_set_i2c_address(ctp, config->use_alt_i2c_addr);

  if (config->skip_config_write == false) {
    err = ctp_hal_send_config(ctp);
    if (err != CTP_ERROR_NONE) {
      return err;
    }

    err = ctp_hal_verify_config(ctp);
    if (err != CTP_ERROR_NONE) {
      return err;
    }
  }

  ctp_resolve_filter(ctp, config->filter);

  uint16_t x_cord_res = 0;
  err = ctp_get_x_cord_resolution(ctp, &x_cord_res);
  if (err != CTP_ERROR_NONE) {
    return err;
  }
  ctp->width = x_cord_res;

  uint16_t y_cord_res = 0;
  err = ctp_get_y_cord_resolution(ctp, &y_cord_res);
  if (err != CTP_ERROR_NONE) {
    return err;
  }
  ctp->height = y_cord_res;

  ctp_touch_list_clear(&ctp->touch_list);
  ctp_hal_isr_sync(ctp);
  ctp->state = CTP_DEVICE_STATE_READY;
  ctp->event_iterator_idx = 0;
  ctp->are_events_pending = false;

  return CTP_ERROR_NONE;
}
