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
 * @file ctp.h
 * @brief GT9271 capacitive touch panel controller driver.
 * @details This driver provides a high-level interface for the Goodix GT9271
 * 10-point capacitive touch controller. It utilizes an event-driven
 * architecture: users poll for changes and then iterate through a stream of
 * touch events.
 */

#ifndef CTP_H
#define CTP_H

#include <gt9271/ctp_platform.h>
#include <gt9271/ctp_types.h>
#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* ==========================================================================
   LIFECYCLE & CONFIGURATION
   ========================================================================== */

/**
 * @brief Initializes the device, sets address, verifies communication, and
 * uploads configuration.
 *
 * This function must be called before any other API calls. It performs the
 * hardware reset sequence, selects the I2C address, and uploads the
 * manufacturer config blob.
 *
 * @param[in] ctp Pointer to the device context handler.
 * @param[in] config Pointer to the configuration structure containing PAL and
 * config array.
 * @return CTP_ERROR_NONE on success, or a specific error code on failure.
 * @post The device is initialized and ready for polling.
 * @note Failure to initialize may leave the hardware in a partially initialized
 * state. This function will reset that state and try again. The user must retry
 * this function until success.
 * @warning This function is blocking for approx. 250 milliseconds. Take any
 * active watchdogs or other processes into consideration.
 */
ctp_error_t ctp_initialize(ctp_device_t* const ctp,
                           const ctp_config_t* const config);

/**
 * @brief Polls the controller for new touch data and updates internal state.
 *
 * This function checks the hardware status register. If new data is available,
 * it reads the coordinate block and updates the internal event list. If an
 * interrupt has been defined then this function will compare that counter value
 * to the handle's internal counter to trigger reads and will equate the
 * internal counter to the external ISR variable.
 *
 * @param[in,out] ctp Pointer to device handler.
 * @param[out] has_change_occurred Set to true if at least one touch event
 * (START, MOVE, or RELEASE) was detected.
 * @return CTP_ERROR_EVENTS_PENDING if events are unconsumed. The caller must
 * drain with @ref ctp_get_next_event() until it returns false, or discard
 * with @ref ctp_clear_all_events(), before polling again. CTP_ERROR_NONE is
 * no error, otherwise specific error code.
 * @pre @ref ctp_initialize() must have been called and returned CTP_ERROR_NONE
 * @note This function must be called before @ref ctp_get_next_event().
 * @note this function is blocking during I2C reads, expect 0.1-6 milliseconds
 * per call depending on use of ISR and freq of I2C communication
 *  */
ctp_error_t ctp_check_for_change(ctp_device_t* const ctp,
                                 bool* const has_change_occurred);

/**
 * @brief Iterates through the pending touch events.
 *
 * This function provides a stream of events that occurred since the last call
 * to ctp_check_for_change(). Each call returns the next available event and
 * automatically clears it from the internal queue.
 *
 * @param[in,out] ctp Pointer to device handler.
 * @param[out] pt Pointer to a touch structure where the event data will be
 * copied.
 * @return true if an event was returned; false if all pending events have been
 * consumed.
 */
bool ctp_get_next_event(ctp_device_t* const ctp, ctp_touch_t* const pt);

/**
 * @brief Discards pending touch events without affecting state machine.
 *
 * Use this function when you need to discard events without resetting the
 * touch tracking state.
 *
 * @param[in,out] ctp Pointer to device handler.
 * @return CTP_ERROR_NONE on success, or a specific error code on failure.
 */
ctp_error_t ctp_clear_all_events(ctp_device_t* const ctp);

/**
 * @brief Refreshes the ESD protection mechanism on the device.
 *
 * The GT9271 includes an ESD (electrostatic discharge) protection mechanism
 * that must be periodically refreshed by the host to maintain its
 * effectiveness. This function writes the required check value to the ESD check
 * register and reads it back to verify the operation succeeded.
 *
 * @details Per datasheet §6.2a, the ESD check register is cleared at
 * initialization and must be written periodically by the driver. Although the
 * datasheet places this register in the "Write Only" section, hardware testing
 * confirms that readback is functional and returns the written value. This
 * function performs both the write and the verification read.
 *
 * @note The datasheet does not specify a required refresh interval. It likely
 * will vary depending on your environment's ESD exposure. Call this function
 * from your main loop or a periodic timer task.
 *
 * @param[in] ctp Pointer to device handler.
 * @return CTP_ERROR_NONE on success, or a specific error code on failure.
 *         Returns CTP_ERROR_ESD_CHECK_FAIL if the readback value does not match
 *         the written value, indicating a communication error or device fault.
 */
ctp_error_t ctp_esd_refresh(const ctp_device_t* const ctp);

/* ==========================================================================
   DEVICE INFORMATION (Read-Only)
   ========================================================================== */

/** @brief Reads the unique product identification number from device
 * memory. Data is in ASCII thus a buffer is used to retain format. */
ctp_error_t ctp_get_product_id(const ctp_device_t* const ctp,
                               uint_least8_t* const product_id_buf,
                               uint_least8_t product_id_buf_len);

/** @brief Reads the 16-bit firmware version from device memory. */
ctp_error_t ctp_get_firmware_version(const ctp_device_t* const ctp,
                                     uint16_t* const firmware_version);

/** @brief Get Vendor ID / module option byte (0x814A).
 *  @note Datasheet describes this as "current mod option information."
 *        Semantics unspecified; may be zero on all units. */
ctp_error_t ctp_get_vendor_id(const ctp_device_t* const ctp,
                              uint_least8_t* const vendor_id);

/* ==========================================================================
   POWER MANAGEMENT
   ========================================================================== */

/**
 * @brief Enters low-power sleep mode.
 * @details Drives the INT pin low, sends the OFF_SCREEN command to the
 * device, then restores INT to input
 * @param[in] ctp Pointer to device handler.
 * @return CTP_ERROR_NONE on success, or error code.
 */
ctp_error_t ctp_enter_sleep(ctp_device_t* const ctp);

/**
 * @brief Exits sleep mode and returns the device to Normal Mode.
 * @details Drives a high-level wake pulse on the INT pin as required by the
 * datasheet.
 * @param[in] ctp Pointer to device handler.
 * @return CTP_ERROR_NONE on success, or error code.
 * @warning this function is blocking for at least 58 milliseconds.
 */
ctp_error_t ctp_exit_sleep(ctp_device_t* const ctp);

/* ==========================================================================
CONFIGURATION & STATUS
========================================================================== */

/**
 * @brief Sets the maximum number of touch points to be tracked by the driver.
 *
 * @param[in] ctp Pointer to device handler.
 * @param[in] touch_point_count Number of points to track (Range: 1 to
 * CTP_MAX_TOUCH_POINTS).
 * @return CTP_ERROR_NONE on success, or an error code if the count is out of
 * bounds.
 */
ctp_error_t ctp_set_number_of_touch_points(ctp_device_t* const ctp,
                                           uint_least8_t touch_point_count);

/**
 * @brief Returns the current limit of tracked touch points.
 * @param[in] ctp Pointer to device handler.
 * @return The maximum number of touch points currently configured for tracking.
 */
uint_least8_t ctp_get_set_number_of_touch_points(const ctp_device_t* const ctp);

/**
 * @brief Returns the number of active touches currently detected on the screen.
 * @details This returns the count from the most recent poll. It is useful for
 * quick checks to see if any interaction is occurring without iterating through
 * events.
 * @param[in] ctp Pointer to device handler.
 * @return Number of active touch points (0 to max_touch_points).
 */
uint_least8_t ctp_get_touch_count(const ctp_device_t* const ctp);

#ifdef __cplusplus
}
#endif

#endif /* CTP_H */
