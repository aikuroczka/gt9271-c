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
 * @file ctp_types.h
 * @brief Type definitions and error codes for the GT9271 driver.
 * @details This file defines the core data structures used throughout the
 * library, including the device context, touch point records, and a
 * comprehensive set of error codes for robust failure analysis.
 */

#ifndef CTP_TYPES_H
#define CTP_TYPES_H

#include <gt9271/ctp_defs.h>
#include <gt9271/ctp_platform.h>
#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief Driver error codes for precise failure diagnosis.
 */
typedef enum ctp_error_t {
  CTP_ERROR_NONE = 0,          ///< Operation completed successfully
  CTP_ERROR_HANDLER_IS_NULL,   ///< Device context pointer is NULL
  CTP_ERROR_CONFIG_IS_NULL,    ///< Device config pointer is NULL
  CTP_ERROR_PLAT_IS_NULL,      ///< Platform interface pointer is NULL
  CTP_ERROR_PLAT_FUNCTS_NULL,  ///< Platform contains functions that are NULL
  CTP_ERROR_PLAT_PINS_NOT_UNIQUE,  ///< Platform pins are equal to each other
  CTP_ERROR_NULL_PTR,              ///< A required data buffer pointer is NULL
  CTP_ERROR_NOT_INITIALIZED,       ///< Function called before ctp_initialize()
  CTP_ERROR_ATTEMPT_WRITE_READ_ONLY_REG,  ///< Attempted to write to a read-only
                                          ///< register
  CTP_ERROR_ATTEMPT_READ_WRITE_ONLY_REG,  ///< Attempted to read from a
                                          ///< write-only register
  CTP_ERROR_CONFIG_NOT_SENT,  ///< Configuration was not uploaded to the device
  CTP_ERROR_CONFIG_INVALID,   ///< Provided config array is NULL, wrong length,
                              ///< or incorrect CRC
  CTP_ERROR_CONFIG_NOT_APPLIED,     ///< Entire config was not written correctly
  CTP_ERROR_CONFIG_RAW_CHECK_FAIL,  ///< Read-back verification of config failed
  CTP_ERROR_DEFS_INVALID,  ///< Internal definition mismatch (e.g., buffer size)
  CTP_ERROR_COMM_TEST_FAIL,  ///< Device did not respond to basic communication
                             ///< test
  CTP_ERROR_EXCEED_MAX_TOUCH_COUNT,  ///< Requested touch count exceeds hardware
                                     ///< limit
  CTP_ERROR_TOUCH_COUNT_ZERO,        ///< Touch count cannot be set to zero
  CTP_ERROR_INDEX_OOB_ATTEMPT,       ///< Index provided is out of array bounds
  CTP_ERROR_I2C,        ///< Low-level I2C communication failure (NACK/Timeout)
  CTP_ERROR_TIMEOUT,    ///< Hardware failed to respond within the time limit
  CTP_ERROR_IS_ASLEEP,  ///< Attempted function call before waking device
  CTP_ERROR_IS_NOT_ASLEEP,      ///< Attempted wake before putting to sleep
  CTP_ERROR_ESD_CHECK_FAIL,     ///< Written and read value to ESD reg did not
                                ///< match
  CTP_ERROR_BUF_LEN_TOO_SMALL,  ///< provided buffer length is insufficient
  CTP_ERROR_EVENTS_PENDING,     ///< Attempted to perform a new check without
                                ///< clearing the event buffer
} ctp_error_t;

/**
 * @brief Touch event types for state-machine tracking.
 */
typedef enum ctp_event_t {
  CTP_EVENT_NONE = 0,  ///< No change in touch state
  CTP_EVENT_START,     ///< Finger just touched the screen
  CTP_EVENT_MOVE,      ///< Existing finger shifted position or size
  CTP_EVENT_RELEASE    ///< Finger was lifted from the screen
} ctp_event_t;

/**
 * @brief Individual touch point data.
 */
typedef struct ctp_touch_t {
  ctp_event_t event;  ///< The transition event detected in the current cycle
  uint16_t x;         ///< X coordinate in pixels
  uint16_t y;         ///< Y coordinate in pixels
  uint16_t size;      ///< Touch area size (used for noise filtering)
  uint_least8_t track_id;  ///< Unique hardware ID assigned to this touch point
  bool is_touched;         ///< Current state: true if finger is present, false
                           ///< otherwise
} ctp_touch_t;

/**
 * @brief Collection of all active touch points and global status.
 */
typedef struct ctp_touch_list_t {
  ctp_touch_t touch[CTP_MAX_TOUCH_POINTS];  ///< Array of touch point records
  uint_least8_t count;       ///< Number of active touches reported by hardware
  uint_least8_t key_status;  ///< Raw bitmask of configured touch keys
} ctp_touch_list_t;

/**
 * @brief Software filter configuration for touch validation.
 * @details Passed to ctp_initialize() via ctp_config_t.filter. Values are
 * copied into the device context at init; later changes to this struct have
 * no effect. Pass NULL to use compile-time defaults.
 */
typedef struct ctp_touch_filter_t {
  /**
   * @brief Maximum allowable size for touch point. Can be used to block `palm`
   * type touches. Set 0 to disable.
   */
  uint16_t max_touch_size;  ///< Max valid touch area (0 = disable)

  /** @brief Minimum allowable size for touch point. Can be be used to filter
   * out implausible or non-finger type touches. Set 0 to disable.
   */
  uint16_t min_touch_size;  ///< Min valid touch area (0 = disable)

  /**
   * @brief Movement deadband in pixels. A MOVE event is generated only when the
   * X or Y delta exceeds this value. Zero means no deadband: any
   * movement generates a MOVE event.
   */
  uint16_t touch_movement_threshold;

  /**
   * @brief Size deadband in pixels. A MOVE event is generated only when the
   * size delta exceeds this value. Zero means no deadband: any
   * change in size generates a MOVE event.
   */
  uint16_t size_change_threshold;

  /**
   * @brief Disabled filter for implausible origin touches. False does not allow
   * touches at (0,0) which would be a common potential noise generated touch
   * point. True allows touches at the origin.
   */
  bool allow_origin_touches;

  /**
   * @brief Disabled filter for touches whose points exceed the dimensions of
   * the screen bounds as derived from device settings.
   */
  bool allow_exceed_bounds_touches;
} ctp_touch_filter_t;

/**
 * @brief Configuration parameters used during device initialization.
 */
typedef struct ctp_config_t {
  const ctp_platform_interface_t* const
      plat;  ///< Pointer to the PAL implementation
  const ctp_touch_filter_t* const filter;  ///< NULL = use defaults
  const uint_least8_t* const
      config_array;  ///< Pointer to manufacturer config blob
  const uint_least8_t
      config_array_length;  ///< Length of the config array in bytes
  volatile uint_least8_t* const
      isr_counter;  ///< Pointer to external ISR counter
  const uint_least8_t
      default_max_touch_points;  ///< Initial touch point limit (1-10)

  const bool use_alt_i2c_addr;  ///< true = 0x14, false = 0x5D

  /** @brief If true, will skip writing config array and performing RAW check
   * @note If true, then config_array can be set to NULL and will not be used.
   * config_array_length value would be ignored and unused.
   */
  const bool skip_config_write;
} ctp_config_t;

typedef enum ctp_device_state_t {
  CTP_DEVICE_STATE_UNINITIALIZED = 0,
  CTP_DEVICE_STATE_READY,
  CTP_DEVICE_STATE_ASLEEP
} ctp_device_state_t;

/**
 * @brief Device context containing platform interface and cached device
 * states.
 * @details This structure acts as the primary handle for the driver. It
 * stores the current state of the hardware and the results of the most recent
 * poll.
 */
typedef struct ctp_device_t {
  const ctp_config_t* config;  ///< Reference to the configuration used at init
  ctp_touch_filter_t filter;   ///< filter params fed in from config
  ctp_device_state_t state;
  ctp_touch_list_t touch_list;  ///< Cached touch data and events
  uint16_t width;   ///< number of pixels wide valid area is, read from config
  uint16_t height;  ///< number of pixels high valid area is, read from config
  uint_least8_t i2c_addr;            ///< Active 7-bit I2C address
  uint_least8_t max_touch_points;    ///< Current active touch point limit
  uint_least8_t event_iterator_idx;  ///< Tracks the next touch point to yield
  uint_least8_t last_isr_count;      ///< tracks isr count during previous check
  uint_least8_t
      rx_buf[CTP_MAX_TOUCH_DATA_BYTES];  ///< Internal buffer for I2C reads
  bool are_events_pending;  ///< true if there are still events pending read
                            ///< via @ref ctp_get_next_event
} ctp_device_t;

#ifdef __cplusplus
}
#endif

#endif  // CTP_TYPES_H
