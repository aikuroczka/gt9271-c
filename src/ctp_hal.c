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
 * @file ctp_hal.c
 * @brief Implementation of the Internal Hardware Abstraction Layer for GT9271.
 * @details This file implements the "glue logic" that translates high-level
 * driver requests into specific I2C and GPIO sequences. It handles register
 * address formatting, hardware synchronization delays, and the critical device
 * initialization sequence.
 */

#include "include/ctp_hal.h"

#include <gt9271/ctp_defs.h>
#include <stdbool.h>
#include <stddef.h>

#include "include/ctp_registers.h"

/* I2C addresses (7-bit) */
#define CTP_I2C_ADDR_DEFAULT (0x5DU)  ///< Default 7-bit address
#define CTP_I2C_ADDR_ALT (0x14U)      ///< Alternative 7-bit address

/* Configuration verification constants */
/** @brief Chunk size used to read back the configuration block. 31 * 6 = 186.
 */
#define CTP_CONFIG_READ_CHUNK_SIZE (31U)

/** @brief Number of chunks to read for RAW check
 * @note CTP_CONFIG_READ_CHUNK_SIZE * CTP_CONFIG_READ_CHUNK_COUNT must equal 186
 * 31 * 6 = 186
 */
#define CTP_CONFIG_READ_CHUNK_COUNT (6U)

/** @brief Array index of CRC byte in a configuration array */
#define CTP_CONFIG_ARRAY_CRC_INDEX (CTP_REG_CONFIG_CRC - CTP_REG_CONFIG_DATA)

/** @brief Mask to extract the least significant byte from a 16-bit word. */
#define CTP_LSB_MASK (0xFFU)

/** @brief Bit shift required to align the MSB of a 16-bit word. */
#define CTP_MSB_SHIFT (8U)

/** @brief Number of bytes for register address header in I2C commands. */
#define CTP_REGISTER_BYTE_COUNT (2U)

/** Timing constants based on GT9271 Datasheet Rev 0.0 */
#define CTP_T2_USEC (10000UL)  ///< time between start and set int pin
#define CTP_T4_USEC (200UL)    ///< time between set int and reset high
#define CTP_T5_USEC (5100UL)   ///< time between reset high and int set low
#define CTP_T3_USEC \
  (50100UL)  ///< time between host set INT low and release control
#define CTP_T6_MINUS_T3_USEC \
  (150000UL)  ///< calibration time after setting address
#define CTP_SLEEP_ENTER_PULSE_US (2000UL)
#define CTP_SLEEP_WAKE_PULSE_US (5000UL)
#define CTP_WAKE_DELAY_BEFORE_USABLE_US (58000UL)
/** Time between ISR trigger and guaranteed register update */
#define CTP_ISR_SYNC_DELAY_US (50U)

/** @brief Compile-time validation of CTP_REG_CONFIG_FRESH is in expected
 * position. */
_Static_assert(
    (CTP_REG_CONFIG_FRESH - CTP_REG_CONFIG_DATA + 1U) ==
        CTP_CONFIG_REQUIRED_LEN,
    "public config length constant disagrees with private register span");

/** @brief Compile-time validation of CTP_MAX_TOUCH_POINTS bound to ensure it is
 * within the valid range for the GT9271. */
_Static_assert((CTP_MAX_TOUCH_POINTS >= 1U) && (CTP_MAX_TOUCH_POINTS <= 10U),
               "CTP_MAX_TOUCH_POINTS must be between 1 and 10 (inclusive)");

/** @brief Compile-time check to CTP_CONFIG_ARRAY_CRC_INDEX definition is
 * correct */
_Static_assert(
    (CTP_CONFIG_ARRAY_CRC_INDEX + 2U) == CTP_CONFIG_REQUIRED_LEN,
    "CTP_CONFIG_ARRAY_CRC_INDEX is located two bytes from the end of the "
    "config array and thus must be equal to (CTP_CONFIG_REQUIRED_LEN - 2U)");

/** @brief Compile-time check for CTP_CONFIG_READ_CHUNK_SIZE and
 * CTP_CONFIG_READ_CHUNK_COUNT to ensure they equal CTP_CONFIG_REQUIRED_LEN
 */
_Static_assert((CTP_CONFIG_READ_CHUNK_SIZE * CTP_CONFIG_READ_CHUNK_COUNT) ==
                   CTP_CONFIG_REQUIRED_LEN,
               "CTP_CONFIG_READ_CHUNK_SIZE * CTP_CONFIG_READ_CHUNK_COUNT must "
               "equal CTP_CONFIG_REQUIRED_LEN");

/**
 * @brief Assembles a 16-bit word from two bytes.
 * @note GT9271 uses Little-Endian format for multi-byte register data.
 */
static inline uint16_t ctp_hal_bytes_to_uint16(const uint_least8_t msb,
                                               const uint_least8_t lsb) {
  return (uint16_t)((uint16_t)(lsb) | ((uint16_t)(msb) << CTP_MSB_SHIFT));
}

/**
 * @brief Validates if a register is writable to prevent invalid I2C
 * transactions.
 */
static inline bool ctp_hal_is_register_writable(const uint16_t reg) {
  if ((reg == CTP_REG_STATUS) || (reg == CTP_REG_COMMAND) ||
      (reg == CTP_REG_ESD_CHECK)) {
    return true;
  }
  if ((reg >= CTP_REG_CONFIG_DATA) && (reg <= CTP_REG_CONFIG_FRESH)) {
    return true;
  }
  return false;
}

/**
 * @brief Validates if a register is readable to prevent I2C bus hangs.
 */
static inline bool ctp_hal_is_register_readable(const uint16_t reg) {
  if (reg == CTP_REG_ESD_CHECK) {
    return true;
  }
  if ((reg >= CTP_REG_PRODUCT_ID) && (reg <= CTP_REG_KEY_VALUE)) {
    return true;
  }
  if ((reg >= CTP_REG_CONFIG_DATA) && (reg <= CTP_REG_CONFIG_FRESH)) {
    return true;
  }
  return false;
}

/**
 * @brief Computes the GT9271 configuration checksum.
 * @details Datasheet 6.2b: register 0x80FF holds the two's complement of the
 * byte sum spanning 0x8047 through 0x80FE. The final byte of the blob
 * (Config_Fresh at 0x8100) is excluded.
 *
 * @param[in] buf Configuration blob starting at 0x8047.
 * @return Computed checksum value.
 */
static uint_least8_t ctp_hal_config_compute_checksum(
    const uint_least8_t* const buf) {
  uint_least16_t sum = 0;
  const uint_least8_t checksum_index = CTP_CONFIG_ARRAY_CRC_INDEX;

  for (uint_least8_t i = 0; i < checksum_index; i++) {
    sum += (uint_least16_t)buf[i];
  }

  const uint_least8_t partial = (uint_least8_t)(sum & 0xFFU);
  return (uint_least8_t)((0x100U - (uint_least16_t)partial) & 0xFFU);
}

/**
 * @brief Sets the physical state of the RESET pin.
 * @param[in] plat Pointer to platform interface.
 * @param[in] is_in_reset true to pull RESET low (active), false to release.
 */
static void ctp_hal_set_reset_state(const ctp_platform_interface_t* const plat,
                                    const bool is_in_reset) {
  /* Reset pin is active low: true (in reset) -> LOW, false (out of reset) ->
   * HIGH */
  plat->gpio_write(plat->pin_reset, !is_in_reset);
}

bool ctp_hal_is_config_crc_valid(const uint_least8_t* const config_array) {
  uint_least8_t crc = ctp_hal_config_compute_checksum(config_array);
  if (crc != config_array[CTP_CONFIG_ARRAY_CRC_INDEX]) {
    return false;
  }
  return true;
}

ctp_error_t ctp_hal_i2c_read_reg(const ctp_device_t* const ctp,
                                 const uint16_t reg, uint_least8_t* const data,
                                 const uint_least8_t len) {
  if (len == 0) {
    return CTP_ERROR_BUF_LEN_TOO_SMALL;
  }
  if (ctp_hal_is_register_readable(reg) == false) {
    return CTP_ERROR_ATTEMPT_READ_WRITE_ONLY_REG;
  }

  /* Format the 16-bit register address into a 2-byte buffer for I2C
   * transmission */
  const uint_least8_t reg_msb = (uint_least8_t)(reg >> CTP_MSB_SHIFT);
  const uint_least8_t reg_lsb = (uint_least8_t)(reg & CTP_LSB_MASK);
  uint_least8_t reg_buf[CTP_REGISTER_BYTE_COUNT] = {reg_msb, reg_lsb};

  bool is_success = ctp->config->plat->i2c_read(
      ctp->i2c_addr, reg_buf, CTP_REGISTER_BYTE_COUNT, data, len);

  return (is_success == false) ? CTP_ERROR_I2C : CTP_ERROR_NONE;
}

ctp_error_t ctp_hal_i2c_write_reg(const ctp_device_t* const ctp,
                                  const uint16_t reg,
                                  const uint_least8_t* const data,
                                  const uint_least8_t len) {
  if (len == 0) {
    return CTP_ERROR_BUF_LEN_TOO_SMALL;
  }
  if (ctp_hal_is_register_writable(reg) == false) {
    return CTP_ERROR_ATTEMPT_WRITE_READ_ONLY_REG;
  }

  const uint_least8_t reg_msb = (uint_least8_t)(reg >> CTP_MSB_SHIFT);
  const uint_least8_t reg_lsb = (uint_least8_t)(reg & CTP_LSB_MASK);
  uint_least8_t reg_buf[CTP_REGISTER_BYTE_COUNT] = {reg_msb, reg_lsb};

  bool is_success = ctp->config->plat->i2c_write(
      ctp->i2c_addr, reg_buf, CTP_REGISTER_BYTE_COUNT, data, len);

  return (is_success == false) ? CTP_ERROR_I2C : CTP_ERROR_NONE;
}

void ctp_hal_isr_sync(ctp_device_t* const ctp) {
  if (ctp->config->isr_counter == NULL) {
    return;
  }
  const uint_least8_t counter = *(ctp->config->isr_counter);
  ctp->last_isr_count = counter;
}

bool ctp_hal_isr_consume_event(ctp_device_t* const ctp) {
  // if ISR flag is not configured, we default to polling mode
  if (ctp->config->isr_counter == NULL) {
    return true;
  }

  const uint_least8_t isr_count = *(ctp->config->isr_counter);
  if (isr_count == ctp->last_isr_count) {
    return false;
  }
  /*
   * Do not call ctp_hal_isr_sync here as there is a small chance the counter
   * has incremented since last read. The counter cache must be set to the first
   * read value to ensure we do not potentially miss any interrupts.
   */
  ctp->last_isr_count = isr_count;

  /* Hardware Sync: Give the GT9271 time to update internal registers after INT
   * pulse */
  ctp->config->plat->delay_usec(CTP_ISR_SYNC_DELAY_US);
  return true;
}

ctp_error_t ctp_hal_get_two_byte_reg_data(const ctp_device_t* const ctp,
                                          const uint16_t reg,
                                          uint16_t* const ret_value) {
  uint_least8_t bytes_lsb_first[2] = {0};
  ctp_error_t err = ctp_hal_i2c_read_reg(ctp, reg, bytes_lsb_first, 2);
  if (err != CTP_ERROR_NONE) {
    return err;
  }

  *ret_value = ctp_hal_bytes_to_uint16(bytes_lsb_first[1], bytes_lsb_first[0]);
  return CTP_ERROR_NONE;
}

ctp_error_t ctp_hal_read_status(const ctp_device_t* const ctp,
                                bool* const has_new_data,
                                uint_least8_t* const touch_points,
                                bool* const large_detect) {
  uint_least8_t status = 0;
  ctp_error_t err = ctp_hal_i2c_read_reg(ctp, CTP_REG_STATUS, &status, 1);
  if (err != CTP_ERROR_NONE) {
    return err;
  }

  *has_new_data = (status & CTP_STATUS_DATA_FLAG) != 0U;
  *touch_points = (status & CTP_STATUS_TOUCH_MASK);
  *large_detect = ((status & CTP_STATUS_LARGE_DETECT) != 0U);

  /* GT9271 Protocol: The status flag must be cleared by writing 0x00 to the
   * register */
  uint_least8_t write_data = CTP_STATUS_REG_CLEAR;
  err = ctp_hal_i2c_write_reg(ctp, CTP_REG_STATUS, &write_data, 1);
  if (err != CTP_ERROR_NONE) {
    return err;
  }

  return CTP_ERROR_NONE;
}

void ctp_hal_set_i2c_address(ctp_device_t* const ctp,
                             const bool use_alt_address) {
  const ctp_platform_interface_t* const plat = ctp->config->plat;

  /* Address Selection Sequence: Requires specific timing on RESET and INT pins
   */
  // set reset state first to ensure no sudden state change
  ctp_hal_set_reset_state(plat, true);
  plat->gpio_set_output(plat->pin_reset);
  plat->gpio_set_output(plat->pin_int);
  // T2 > 10ms
  plat->delay_usec(CTP_T2_USEC);

  plat->gpio_write(plat->pin_int, use_alt_address);  // HIGH = 0x14, LOW = 0x5D

  // T4 > 100us
  plat->delay_usec(CTP_T4_USEC);
  ctp_hal_set_reset_state(plat, false);

  // T5 > 5ms
  plat->delay_usec(CTP_T5_USEC);
  plat->gpio_write(plat->pin_int, 0);

  /* Restore INT pin to input mode for interrupt sensing */
  // T3 > 50ms
  plat->delay_usec(CTP_T3_USEC);
  plat->gpio_set_input(plat->pin_int);

  ctp->i2c_addr = use_alt_address ? CTP_I2C_ADDR_ALT : CTP_I2C_ADDR_DEFAULT;

  // wait for calibration, already waiting T3, do rest of T6
  plat->delay_usec(CTP_T6_MINUS_T3_USEC);
}

ctp_error_t ctp_hal_verify_config(const ctp_device_t* const ctp) {
  const uint_least8_t version_index = 0;
  const uint_least8_t fresh_index =
      (uint_least8_t)(CTP_REG_CONFIG_FRESH - CTP_REG_CONFIG_DATA);
  const uint_least8_t* const expected = ctp->config->config_array;

  for (uint_least8_t i = 0; i < CTP_CONFIG_READ_CHUNK_COUNT; i++) {
    uint_least8_t config_read_data[CTP_CONFIG_READ_CHUNK_SIZE] = {0};
    uint_least8_t start_index = (uint_least8_t)(CTP_CONFIG_READ_CHUNK_SIZE * i);
    ctp_error_t err =
        ctp_hal_i2c_read_reg(ctp, (uint16_t)(CTP_REG_CONFIG_DATA + start_index),
                             config_read_data, CTP_CONFIG_READ_CHUNK_SIZE);
    if (err != CTP_ERROR_NONE) {
      return err;
    }

    for (uint_least8_t j = 0; j < CTP_CONFIG_READ_CHUNK_SIZE; j++) {
      uint_least8_t index = (uint_least8_t)(start_index + j);
      if ((index == version_index) || (index == fresh_index)) {
        continue;
      }
      if (config_read_data[j] != expected[start_index + j]) {
        return CTP_ERROR_CONFIG_RAW_CHECK_FAIL;
      }
    }
  }

  return CTP_ERROR_NONE;
}

ctp_error_t ctp_hal_send_config(const ctp_device_t* const ctp) {
  ctp_error_t err =
      ctp_hal_i2c_write_reg(ctp, CTP_REG_CONFIG_DATA, ctp->config->config_array,
                            ctp->config->config_array_length);

  return ((err == CTP_ERROR_NONE) ? CTP_ERROR_NONE : err);
}

void ctp_hal_parse_data_into_touch(ctp_touch_t* const touch,
                                   const uint_least8_t* const data) {
  touch->track_id = data[CTP_TOUCH_DATA_TRACK_ID_OFFSET];

  touch->x = ctp_hal_bytes_to_uint16(data[CTP_TOUCH_DATA_X_HIGH_OFFSET],
                                     data[CTP_TOUCH_DATA_X_LOW_OFFSET]);

  touch->y = ctp_hal_bytes_to_uint16(data[CTP_TOUCH_DATA_Y_HIGH_OFFSET],
                                     data[CTP_TOUCH_DATA_Y_LOW_OFFSET]);

  touch->size = ctp_hal_bytes_to_uint16(data[CTP_TOUCH_DATA_SIZE_HIGH_OFFSET],
                                        data[CTP_TOUCH_DATA_SIZE_LOW_OFFSET]);

  touch->is_touched = false;
  touch->event = CTP_EVENT_NONE;
}

void ctp_hal_prepare_for_sleep(const ctp_platform_interface_t* const plat) {
  if (plat == NULL) {
    return;
  }
  plat->gpio_set_output(plat->pin_int);
  plat->gpio_write(plat->pin_int, false);
  plat->delay_usec(CTP_SLEEP_ENTER_PULSE_US);
}

void ctp_hal_wake_from_sleep(const ctp_platform_interface_t* const plat) {
  if (plat == NULL) {
    return;
  }
  plat->gpio_set_output(plat->pin_int);
  plat->gpio_write(plat->pin_int, true);
  plat->delay_usec(CTP_SLEEP_WAKE_PULSE_US);
  plat->gpio_set_input(plat->pin_int);

  // must wait at least 58ms before you can communicate with the device
  plat->delay_usec(CTP_WAKE_DELAY_BEFORE_USABLE_US);
}
