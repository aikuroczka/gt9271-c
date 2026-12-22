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
 * @file ctp_hal.h
 * @brief Internal Hardware Abstraction Layer (HAL) for GT9271.
 * @details This header defines the internal helper functions that bridge the
 * gap between the public API and the platform-specific callbacks.
 * These functions handle the specific I2C protocol requirements of the GT9271,
 * such as register address formatting and status flag management.
 *
 * @note Validation policy: ctp handles and their stored member pointers are
 * validated once at the public API's state validator and are not re-checked
 * here. Arguments that are addresses of locals, array elements, or struct
 * members are non-NULL by construction and carry no NULL precondition. Only
 * semantically optional values (e.g. isr_counter) are checked at point of use.
 */

#ifndef CTP_HAL_H
#define CTP_HAL_H

#include <gt9271/ctp_types.h>
#include <stdbool.h>
#include <stdint.h>

/**
 * @brief Reads a block of data from a specific device register.
 * @details Wraps the platform I2C read to handle the 16-bit register address
 * formatting required by the GT9271.
 *
 * @param[in] ctp Pointer to device context.
 * @param[in] reg The 16-bit register address to read from.
 * @param[out] data Buffer to store the received bytes; must reference at
 *                  least len writable bytes.
 * @param[in] len Number of bytes to read.
 * @return CTP_ERROR_NONE on success, otherwise error code
 */
ctp_error_t ctp_hal_i2c_read_reg(const ctp_device_t* const ctp,
                                 const uint16_t reg, uint_least8_t* const data,
                                 const uint_least8_t len);

/**
 * @brief Writes a block of data to a specific device register.
 * @details Wraps the platform I2C write to handle the 16-bit register address
 * formatting required by the GT9271.
 *
 * @param[in] ctp Pointer to device context.
 * @param[in] reg The 16-bit register address to write to.
 * @param[in] data Buffer containing the data to be written; must reference at
 *                  least len readable bytes.
 * @param[in] len Length of the data buffer.
 * @return CTP_ERROR_NONE on success, otherwise error code
 */
ctp_error_t ctp_hal_i2c_write_reg(const ctp_device_t* const ctp,
                                  const uint16_t reg,
                                  const uint_least8_t* const data,
                                  const uint_least8_t len);

/**
 * @brief Syncs user-provided ISR counter to the internal counter
 * @param[in] ctp Pointer to device context.
 */
void ctp_hal_isr_sync(ctp_device_t* const ctp);

/**
 * @brief Consumes a pending ISR event and applies the hardware sync delay.
 *
 * @details Reads the external ISR counter. If it differs from the cached
 * value, caches the observed value and delays for CTP_ISR_SYNC_DELAY_US.
 * If isr_counter is NULL, polling mode is assumed and true is returned.
 *
 * @param[in,out] ctp Device context.
 * @return true if new data may be available or if isr_counter is NULL; false
 * otherwise.
 *
 * @note Multiple ISR events between polls consume as one event. The GT9271
 * holds only the latest coordinates, so a reasonable polling rate is required.
 */
bool ctp_hal_isr_consume_event(ctp_device_t* const ctp);

/**
 * @brief Helper to read a uint16 from two uint8 registers.
 * @param[in] ctp Pointer to device context.
 * @param[in] reg The 16-bit register address.
 * @param[out] ret_value Pointer to store the resulting 16-bit value.
 * @return CTP_ERROR_NONE on success, otherwise error code
 */
ctp_error_t ctp_hal_get_two_byte_reg_data(const ctp_device_t* const ctp,
                                          const uint16_t reg,
                                          uint16_t* const ret_value);

/**
 * @brief Reads the device status register and clears the data flag.
 * @details This function reads the status register to determine if new touch
 * data is available and how many points are active. It then writes a clear
 * command to the status register as required by the GT9271 protocol.
 *
 * @param[in] ctp Pointer to device context.
 * @param[out] has_new_data Set to true if CTP_STATUS_DATA_FLAG is set.
 * @param[out] touch_points Number of active touch points reported by the chip.
 * @param[out] large_detect Raw status bit 6; semantics unverified
 * @return CTP_ERROR_NONE on success, otherwise error code
 */
ctp_error_t ctp_hal_read_status(const ctp_device_t* const ctp,
                                bool* const has_new_data,
                                uint_least8_t* const touch_points,
                                bool* const large_detect);

/**
 * @brief Executes the hardware sequence to set the I2C address.
 * @details Performs the specific timing sequence of RESET and INT pin
 * manipulation required by the GT9271 to select between default (0x5D)
 * and alternative (0x14) addresses.
 *
 * @param[in] ctp Pointer to device context. Pointers must already be checked.
 * @param[in] use_alt_address true for 0x14, false for 0x5D.
 * @pre Should only be called once during initialization after pointer checks
 */
void ctp_hal_set_i2c_address(ctp_device_t* const ctp,
                             const bool use_alt_address);

/**
 * @brief Validates the GT9271 configuration checksum.
 *
 * Computes the two's complement checksum over the configuration data and
 * compares it against the stored checksum byte. Per datasheet §6.2b, the
 * checksum at register 0x80FF is the complement of the byte sum spanning
 * 0x8047 through 0x80FE.
 *
 * @details This is a host-side validation. It verifies that a configuration
 * blob is internally consistent before writing it to the device. It does not
 * verify that the device accepted or stored the configuration correctly.
 *
 * The checksum covers indices 0 through CTP_CONFIG_ARRAY_CRC_INDEX - 1
 * (register range 0x8047-0x80FE), excluding the checksum byte at
 * CTP_CONFIG_ARRAY_CRC_INDEX and the Config_Fresh byte immediately after it.
 *
 * @param[in] config_array Pointer to the configuration blob of length
 * CTP_CONFIG_REQUIRED_LEN (186); guaranteed by ctp_initialize().
 * @return true if the computed checksum matches the stored checksum byte;
 *         false otherwise.
 * @note A false result indicates the blob is corrupted or was generated with
 *       an incorrect checksum. Do not write an invalid blob to the device.
 */
bool ctp_hal_is_config_crc_valid(const uint_least8_t* const config_array);

/**
 * @brief Verifies that the configuration was correctly written to the device.
 * @details Reads the configuration block back from the device in
 * chunks and compares it against the local array. The version byte (index 0)
 * and the Config_Fresh byte (last index) are skipped, as these may legitimately
 * differ after a config write.
 *
 * @param[in] ctp Pointer to device context.
 * @return CTP_ERROR_NONE if data matches; otherwise error code
 */
ctp_error_t ctp_hal_verify_config(const ctp_device_t* const ctp);

/**
 * @brief Uploads the configuration array to the device registers.
 * @param[in] ctp Pointer to device context.
 * @return CTP_ERROR_NONE on success, otherwise error code
 */
ctp_error_t ctp_hal_send_config(const ctp_device_t* const ctp);

/**
 * @brief Parses raw I2C bytes into a structured touch point.
 * @details Extracts track ID, X/Y coordinates, and size from the 8-byte
 * hardware record format.
 *
 * @param[out] touch Structure to be populated.
 * @param[in] data Raw byte array read from the device; must reference at
 *                 least CTP_BYTES_PER_TOUCH readable bytes.
 */
void ctp_hal_parse_data_into_touch(ctp_touch_t* const touch,
                                   const uint_least8_t* const data);

/**
 * @brief Prepares the hardware for sleep mode by driving the INT pin low.
 * @param[in] plat Pointer to platform interface.
 */
void ctp_hal_prepare_for_sleep(const ctp_platform_interface_t* const plat);

/**
 * @brief Wakes the device from sleep mode by pulsing the INT pin high.
 * @param[in] plat Pointer to platform interface.
 * @warning This function blocks for approximately 63 milliseconds: a 5 ms
 * wake pulse followed by the 58 ms post-wake usable delay.
 */
void ctp_hal_wake_from_sleep(const ctp_platform_interface_t* const plat);

#endif  // CTP_HAL_H
