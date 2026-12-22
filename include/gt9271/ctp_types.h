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
 * @brief Driver error codes.
 * @details Grouped by category. Values are explicit for ABI stability;
 * do not reorder existing entries. New codes append within their group.
 */
typedef enum ctp_error_t {
  /* ------------------------------------------------------------------
     Success
     ------------------------------------------------------------------ */
  CTP_ERROR_NONE = 0,

  /* ------------------------------------------------------------------
     API entry validation (caller passed bad arguments or wrong state)
     ------------------------------------------------------------------ */
  CTP_ERROR_HANDLER_IS_NULL = 10,       ///< Device context pointer is NULL
  CTP_ERROR_CONFIG_IS_NULL = 11,        ///< Config pointer is NULL
  CTP_ERROR_PLAT_IS_NULL = 12,          ///< Platform interface pointer is NULL
  CTP_ERROR_PLAT_FUNCTS_NULL = 13,      ///< Platform contains NULL callbacks
  CTP_ERROR_PLAT_PINS_NOT_UNIQUE = 14,  ///< pin_int == pin_reset
  CTP_ERROR_NULL_PTR = 15,              ///< Required buffer pointer is NULL
  CTP_ERROR_BUF_LEN_TOO_SMALL = 16,     ///< Buffer length insufficient
  CTP_ERROR_NOT_INITIALIZED = 17,       ///< Called before ctp_initialize()

  /* ------------------------------------------------------------------
     State machine violations
     ------------------------------------------------------------------ */
  CTP_ERROR_IS_ASLEEP = 20,       ///< Operation requires READY state
  CTP_ERROR_IS_NOT_ASLEEP = 21,   ///< Operation requires ASLEEP state
  CTP_ERROR_EVENTS_PENDING = 22,  ///< Events not drained before poll

  /* ------------------------------------------------------------------
     Configuration
     ------------------------------------------------------------------ */
  CTP_ERROR_CONFIG_INVALID = 30,  ///< Array NULL, wrong length, or bad CRC
  CTP_ERROR_CONFIG_RAW_CHECK_FAIL = 31,  ///< Read-back verification failed

  /* ------------------------------------------------------------------
     Hardware / bus
     ------------------------------------------------------------------ */
  CTP_ERROR_I2C = 40,  ///< I2C failure (NACK or timeout)
  CTP_ERROR_ATTEMPT_WRITE_READ_ONLY_REG = 43,
  CTP_ERROR_ATTEMPT_READ_WRITE_ONLY_REG = 44,
  CTP_ERROR_ESD_CHECK_FAIL = 45,  ///< ESD readback mismatch

  /* ------------------------------------------------------------------
     Parameter / logic
     ------------------------------------------------------------------ */
  CTP_ERROR_EXCEED_MAX_TOUCH_COUNT = 50,  ///< Touch count > hardware max
  CTP_ERROR_TOUCH_COUNT_ZERO = 51,        ///< Touch count is zero

  /* ------------------------------------------------------------------
     Internal / definition
     ------------------------------------------------------------------ */
  CTP_ERROR_DEFS_INVALID = 60  ///< Internal mismatch (buffer size, etc.)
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
  uint_least8_t count;  ///< Valid active touches from last poll

  /**
   * @brief Raw "large area detect" flag from status register bit 6.
   *
   * @note The GT9271 Rev.00 datasheet defines this bit without specifying
   *       the trigger condition. Empirically it appears to assert on touches
   *       exceeding a size threshold, but this is unverified. Exposed as a
   *       raw flag with no interpretation. Verify against your panel before
   *       relying on it.
   */
  bool large_detect;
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
   * @brief Filter for implausible origin touches. False does not allow
   * touches at (0,0) which would be a common potential noise generated touch
   * point. True allows touches at the origin.
   */
  bool allow_origin_touches;

  /**
   * @brief Filter for touches outside the configured screen bounds. False
   * rejects touches whose X or Y coordinate exceeds the device resolution.
   * True allows out-of-bounds touches.
   */
  bool allow_exceed_bounds_touches;
} ctp_touch_filter_t;

/**
 * @brief Configuration parameters used during device initialization.
 * @note Lifetime requirements after ctp_initialize() returns:
 * - config->plat must remain valid for the device's lifetime
 * - config->isr_counter must remain valid if non-NULL
 * File-scope or static storage satisfies both. Stack-allocated config in a
 * setup/loop pattern does not.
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

/**
 * @brief State of device handler for API function entry validity check
 */
typedef enum ctp_device_state_t {
  /**
   * Waiting for @ref ctp_initialize() call
   */
  CTP_DEVICE_STATE_UNINITIALIZED = 0,

  /**
   *  Typical operating state after initialization
   */
  CTP_DEVICE_STATE_READY,

  /**
   * Entered after calling @ref ctp_enter_sleep(), must
   * call @ref ctp_exit_sleep() or re-initialize to exit
   */
  CTP_DEVICE_STATE_ASLEEP
} ctp_device_state_t;

/**
 * @brief Device context.
 *
 * @warning All member fields must not be modified by application code.
 *          Doing so bypasses state validation and may cause undefined
 *          behavior. ctp_initialize() overwrites all fields, so pre-existing
 *          values in a reused device context are harmless.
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
