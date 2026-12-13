/**
 * @file arduino_basic.cpp
 * @brief Basic integration example for the GT9271 driver on Arduino.
 * @details Demonstrates PAL implementation and event-driven touch processing.
 */

#include <Arduino.h>
#include <Wire.h>
#include <gt9271/ctp.h>
#include <gt9271/ctp_defs.h>
#include <gt9271/ctp_version.h>

#include "reference_config/reference_config_800x480.h"

/* ==========================================================================
   Hardware configuration
   ========================================================================== */

#define CTP_INTERRUPT_PIN (3U) /* Do NOT place external pull-up */
#define CTP_RESET_PIN (2U)     /* Requires external 10kOhm pull-up */

#define I2C_WIRE_BUFFER_SIZE (32U)
#define I2C_MAX_DATA_CHUNK \
  (I2C_WIRE_BUFFER_SIZE - 2U) /* Minus 2 for reg bytes */

/* ==========================================================================
   Global state
   ========================================================================== */

volatile uint_least8_t g_ctp_isr_counter = 0;
ctp_device_t g_ctp;

/* ==========================================================================
   PAL implementation
   ========================================================================== */

static void platform_delay_us(const uint32_t delay_us) {
  delayMicroseconds(delay_us);
}

static void platform_set_pin_input(const uint16_t pin) { pinMode(pin, INPUT); }

static void platform_set_pin_output(const uint16_t pin) {
  pinMode(pin, OUTPUT);
}

static void platform_gpio_write(const uint16_t pin, const bool is_high) {
  digitalWrite(pin, is_high ? HIGH : LOW);
}

/**
 * @brief I2C write using Arduino Wire.
 * @details Chunks writes if data exceeds the Wire buffer. The GT9271 register
 * address is advanced by the data offset for each chunk.
 */
static bool platform_i2c_write(const uint_least8_t addr,
                               const uint_least8_t* const reg_buf,
                               const uint_least8_t reg_buf_len,
                               const uint_least8_t* const data_buf,
                               const uint_least8_t data_buf_len) {
  uint16_t reg_addr;
  uint16_t offset = 0;
  int error;

  if ((reg_buf == NULL) || (data_buf == NULL)) {
    return false;
  }

  if (reg_buf_len != 2) {
    return false;
  }

  reg_addr = (uint16_t)(((uint16_t)reg_buf[0] << 8) | (uint16_t)reg_buf[1]);

  while (offset < (uint16_t)data_buf_len) {
    uint16_t chunk_len = (uint16_t)data_buf_len - offset;
    uint16_t target_addr = (uint16_t)(reg_addr + offset);

    if (chunk_len > I2C_MAX_DATA_CHUNK) {
      chunk_len = I2C_MAX_DATA_CHUNK;
    }

    Wire.beginTransmission((int)addr);
    Wire.write((uint8_t)((target_addr >> 8) & 0xFFU));
    Wire.write((uint8_t)(target_addr & 0xFFU));

    for (uint16_t i = 0; i < chunk_len; i++) {
      Wire.write(data_buf[offset + i]);
    }

    error = Wire.endTransmission();

    if (error != 0) {
      Serial.print("I2C write error: ");
      Serial.println(error);
      return false;
    }

    offset += chunk_len;
  }

  return true;
}

/**
 * @brief I2C read using Arduino Wire.
 * @details Uses STOP then START, which was verified to work with the GT9271.
 */
static bool platform_i2c_read(const uint_least8_t addr,
                              const uint_least8_t* const tx_reg_buf,
                              const uint_least8_t tx_reg_buf_len,
                              uint_least8_t* const rx_buf,
                              const uint_least8_t rx_len) {
  uint16_t bytes_read_total = 0;

  if ((tx_reg_buf == NULL) || (rx_buf == NULL)) {
    return false;
  }

  Wire.beginTransmission((int)addr);

  for (uint_least8_t i = 0; i < tx_reg_buf_len; i++) {
    Wire.write(tx_reg_buf[i]);
  }

  if (Wire.endTransmission() != 0) {
    Serial.println("I2C register set failed");
    return false;
  }

  while (bytes_read_total < (uint16_t)rx_len) {
    uint16_t remaining = (uint16_t)rx_len - bytes_read_total;
    uint16_t chunk_size = remaining;
    uint8_t bytes_received;

    if (chunk_size > I2C_WIRE_BUFFER_SIZE) {
      chunk_size = I2C_WIRE_BUFFER_SIZE;
    }

    Wire.requestFrom((int)addr, (int)chunk_size);
    bytes_received = (uint8_t)Wire.available();

    if (bytes_received == 0) {
      Serial.println("I2C read timeout");
      return false;
    }

    for (uint8_t i = 0; i < bytes_received; i++) {
      rx_buf[bytes_read_total + i] = Wire.read();
    }

    bytes_read_total += bytes_received;
  }

  return true;
}

/* ==========================================================================
   Driver configuration
   ========================================================================== */

const ctp_platform_interface_t g_ctp_plat = {
    .gpio_set_input = platform_set_pin_input,
    .gpio_set_output = platform_set_pin_output,
    .i2c_write = platform_i2c_write,
    .i2c_read = platform_i2c_read,
    .gpio_write = platform_gpio_write,
    .delay_usec = platform_delay_us,
    .pin_reset = CTP_RESET_PIN,
    .pin_int = CTP_INTERRUPT_PIN};

const ctp_config_t g_ctp_config = {
    .plat = &g_ctp_plat,
    .filter = NULL,
    .config_array = g_ctp_config_800x480,
    .config_array_length = g_ctp_config_800x480_len,
    .isr_counter = &g_ctp_isr_counter,
    .default_max_touch_points = 10,
    .use_alt_i2c_addr = false,
    .skip_config_write = false,
};

static void ctp_interrupt() { g_ctp_isr_counter++; }

/* ==========================================================================
   Application
   ========================================================================== */

static void ctp_print_event(const ctp_touch_t* const pt) {
  Serial.print("ID ");
  Serial.print(pt->track_id);
  Serial.print(" [");
  Serial.print(pt->x);
  Serial.print(",");
  Serial.print(pt->y);
  Serial.print("] ");

  switch (pt->event) {
    case CTP_EVENT_START:
      Serial.print("TOUCHED");
      break;

    case CTP_EVENT_MOVE:
      Serial.print("MOVED");
      break;

    case CTP_EVENT_RELEASE:
      Serial.print("RELEASED");
      break;

    default:
      Serial.print("UNKNOWN");
      break;
  }

  Serial.print(" size=");
  Serial.print(pt->size);
  Serial.print(" touched=");
  Serial.println(pt->is_touched ? "true" : "false");
}

static void ctp_service(void) {
  bool has_change = false;
  ctp_error_t err;

  err = ctp_check_for_change(&g_ctp, &has_change);

  if (err != CTP_ERROR_NONE) {
    Serial.print("ctp_check_for_change error: ");
    Serial.println((int)err);
    return;
  }

  if (has_change == false) {
    return;
  }

  Serial.print("Active touches: ");
  Serial.println((int)ctp_get_touch_count(&g_ctp));

  ctp_touch_t pt;

  while (ctp_get_next_event(&g_ctp, &pt) == true) {
    ctp_print_event(&pt);
  }
}

static void ctp_initialize_or_retry(void) {
  ctp_error_t err;

  do {
    err = ctp_initialize(&g_ctp, &g_ctp_config);

    if (err == CTP_ERROR_NONE) {
      break;
    }

    Serial.print("CTP init failed: ");
    Serial.println((int)err);
    delay(1000);
  } while (true);
}

void setup() {
  Serial.begin(9600);
  Wire.begin();
  Wire.setClock(400000);

  Serial.print("CTP driver version: ");
  Serial.println(CTP_VERSION);

  ctp_initialize_or_retry();

  attachInterrupt(digitalPinToInterrupt(CTP_INTERRUPT_PIN), ctp_interrupt,
                  FALLING);

  Serial.print("Device address: 0x");
  Serial.println(g_ctp.i2c_addr, HEX);

  Serial.print("Panel width: ");
  Serial.println(g_ctp.width);

  Serial.print("Panel height: ");
  Serial.println(g_ctp.height);
}

void loop() {
  static uint32_t loop_counter = 0;
  static uint64_t time_sum_us = 0;

  const uint64_t start_us = micros();

  ctp_service();

  time_sum_us += (uint64_t)(micros() - start_us);
  loop_counter++;

  if (loop_counter >= 1000U) {
    const double avg_us = (double)time_sum_us / 1000.0;

    Serial.print("Average ctp_service time: ");
    Serial.print(avg_us, 2);
    Serial.println(" us");

    time_sum_us = 0;
    loop_counter = 0;

    /*
     * Optional periodic ESD refresh. Adjust interval to your application.
     *
     ctp_error_t err = ctp_esd_refresh(&g_ctp);
     if (err != CTP_ERROR_NONE) {
         Serial.print("ESD refresh failed: ");
         Serial.println((int)err);
     }
     */
  }

  delay(1);
}
