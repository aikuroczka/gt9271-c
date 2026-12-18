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
 * See the License for the specific language governing permissions and
 * limitations under the License.
 */

/**
 * @file linux_basic.c
 * @brief Basic integration example for the GT9271 driver on Linux (Raspberry
 * Pi 5).
 * @details Single-file rig: implements the PAL over libgpiod v2 and the i2c-dev
 *          I2C_RDWR interface, then runs the event-driven touch loop.
 *
 * I2C must be enabled on the target device via `sudo raspi-config`
 *
 *  Run (caller needs access to the i2c and gpio devices, e.g. groups
 * `i2c`/`gpio`):
 * @code
 *   ./linux_basic [/dev/i2c-1] [/dev/gpiochip0]
 * @endcode
 *
 * Wiring:
 *  - INT: no external pull-up. Requested as high-impedance input; the panel
 * drives it.
 *  - RST: external ~10 kOhm pull-up required.
 *
 * Notes:
 *  - The driver is polled (isr_counter == NULL). Wiring the INT line to a
 * counter is a one-line change, identical to the Arduino example.
 */

#include <errno.h>
#include <fcntl.h>
#include <gpiod.h>
#include <gt9271/ctp.h>
#include <gt9271/ctp_defs.h>
#include <gt9271/ctp_version.h>
#include <linux/i2c-dev.h>
#include <linux/i2c.h>
#include <signal.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <sys/ioctl.h>
#include <time.h>
#include <unistd.h>

#include "reference_config/reference_config_800x480.h"

/* ==========================================================================
   Hardware configuration
   ========================================================================== */

/** Upper bound on accepted line offsets. */
#define CTP_LINUX_MAX_LINE_OFFSET (64U)

/** Staging buffer for reg + payload.     */
#define CTP_LINUX_I2C_WR_BUF_SIZE (512U)

/** GT9271 register addressing is 16-bit. */
#define CTP_LINUX_REG_ADDR_LEN (2U)

#define CTP_LINUX_RESET_PIN ((uint16_t)27U)
#define CTP_LINUX_INT_PIN ((uint16_t)4U)

#define CTP_LINUX_POLL_INTERVAL_US (10000U)

#define CTP_LINUX_I2C_DEV_PATH "/dev/i2c-1"
#define CTP_LINUX_GPIOCHIP_PATH "/dev/gpiochip0"

/* ==========================================================================
   Transport state
   ==========================================================================
 */

typedef enum ctp_linux_line_state_t {
  CTP_LINUX_LINE_NONE = 0,
  CTP_LINUX_LINE_INPUT,
  CTP_LINUX_LINE_OUTPUT
} ctp_linux_line_state_t;

/** @brief Owned GPIO line: request handle, current direction, last driven
 * level. */
typedef struct ctp_linux_line_t {
  struct gpiod_line_request* request;
  ctp_linux_line_state_t state;
  bool value;
} ctp_linux_line_t;

/** @brief Everything the PAL owns: gpiod chip, i2c file descriptor, line table.
 */
typedef struct ctp_linux_transport_t {
  struct gpiod_chip* chip;
  int i2c_fd;
  ctp_linux_line_t lines[CTP_LINUX_MAX_LINE_OFFSET];
} ctp_linux_transport_t;

static ctp_linux_transport_t g_ctp_linux_plat_state = {.chip = NULL,
                                                       .i2c_fd = -1};
// static ctp_device_t g_ctp;
static volatile sig_atomic_t g_ctp_linux_running = 1;

/* ==========================================================================
   PAL: GPIO
   ========================================================================== */

/** @brief Release a line request, if held. The cached level is preserved. */
static void ctp_linux_line_release(const uint16_t pin) {
  if (pin >= CTP_LINUX_MAX_LINE_OFFSET) {
    return;
  }

  if (g_ctp_linux_plat_state.lines[pin].request != NULL) {
    gpiod_line_request_release(g_ctp_linux_plat_state.lines[pin].request);
    g_ctp_linux_plat_state.lines[pin].request = NULL;
  }

  g_ctp_linux_plat_state.lines[pin].state = CTP_LINUX_LINE_NONE;
}

/**
 * @brief Request a line in the requested direction.
 * @details Inputs are configured with bias disabled (high impedance) because
 * the GT9271 actively drives the INT line. Objects returned by libgpiod may be
 * freed once the request is issued; the free functions tolerate NULL.
 */
static struct gpiod_line_request* ctp_linux_request_line(const uint16_t pin,
                                                         const bool output,
                                                         const bool high) {
  struct gpiod_line_settings* settings = gpiod_line_settings_new();
  struct gpiod_line_config* line_cfg = NULL;
  struct gpiod_request_config* req_cfg = NULL;
  struct gpiod_line_request* request = NULL;
  unsigned int offset = (unsigned int)pin;

  if ((settings == NULL) || (g_ctp_linux_plat_state.chip == NULL)) {
    gpiod_line_settings_free(settings);
    return NULL;
  }

  line_cfg = gpiod_line_config_new();
  req_cfg = gpiod_request_config_new();

  if ((line_cfg != NULL) && (req_cfg != NULL)) {
    gpiod_line_settings_set_direction(
        settings,
        output ? GPIOD_LINE_DIRECTION_OUTPUT : GPIOD_LINE_DIRECTION_INPUT);

    if (output == true) {
      gpiod_line_settings_set_output_value(
          settings, high ? GPIOD_LINE_VALUE_ACTIVE : GPIOD_LINE_VALUE_INACTIVE);
    } else {
      gpiod_line_settings_set_bias(settings, GPIOD_LINE_BIAS_DISABLED);
    }

    if (gpiod_line_config_add_line_settings(line_cfg, &offset, 1U, settings) ==
        0) {
      gpiod_request_config_set_consumer(req_cfg, "gt9271_linux");
      request = gpiod_chip_request_lines(g_ctp_linux_plat_state.chip, req_cfg,
                                         line_cfg);
    }
  }

  gpiod_line_settings_free(settings);
  gpiod_line_config_free(line_cfg);
  gpiod_request_config_free(req_cfg);

  return request;
}

static void ctp_linux_gpio_set_output(const uint16_t pin) {
  if ((pin >= CTP_LINUX_MAX_LINE_OFFSET) ||
      (g_ctp_linux_plat_state.chip == NULL)) {
    return;
  }

  if ((g_ctp_linux_plat_state.lines[pin].request != NULL) &&
      (g_ctp_linux_plat_state.lines[pin].state == CTP_LINUX_LINE_OUTPUT)) {
    return; /* Already owned in the requested direction. */
  }

  ctp_linux_line_release(pin);

  g_ctp_linux_plat_state.lines[pin].request = ctp_linux_request_line(
      pin, true, g_ctp_linux_plat_state.lines[pin].value);

  if (g_ctp_linux_plat_state.lines[pin].request != NULL) {
    g_ctp_linux_plat_state.lines[pin].state = CTP_LINUX_LINE_OUTPUT;
  } else {
    fprintf(
        stderr,
        "ctp: cannot acquire pin %u as output (owned by another consumer?)\n",
        (unsigned)pin);
  }
}

static void ctp_linux_gpio_set_input(const uint16_t pin) {
  if ((pin >= CTP_LINUX_MAX_LINE_OFFSET) ||
      (g_ctp_linux_plat_state.chip == NULL)) {
    return;
  }

  if ((g_ctp_linux_plat_state.lines[pin].request != NULL) &&
      (g_ctp_linux_plat_state.lines[pin].state == CTP_LINUX_LINE_INPUT)) {
    return;
  }

  ctp_linux_line_release(pin);

  g_ctp_linux_plat_state.lines[pin].request =
      ctp_linux_request_line(pin, false, false);

  if (g_ctp_linux_plat_state.lines[pin].request != NULL) {
    g_ctp_linux_plat_state.lines[pin].state = CTP_LINUX_LINE_INPUT;
  } else {
    fprintf(stderr, "ctp: cannot acquire pin %u as input\n", (unsigned)pin);
  }
}

static void ctp_linux_gpio_write(const uint16_t pin, const bool state) {
  if ((pin >= CTP_LINUX_MAX_LINE_OFFSET) ||
      (g_ctp_linux_plat_state.lines[pin].request == NULL)) {
    return;
  }

  if (g_ctp_linux_plat_state.lines[pin].state != CTP_LINUX_LINE_OUTPUT) {
    return;
  }

  g_ctp_linux_plat_state.lines[pin].value = state;

  if (gpiod_line_request_set_value(
          g_ctp_linux_plat_state.lines[pin].request, (unsigned int)pin,
          state ? GPIOD_LINE_VALUE_ACTIVE : GPIOD_LINE_VALUE_INACTIVE) < 0) {
    fprintf(stderr, "ctp: cannot drive pin %u\n", (unsigned)pin);
  }
}

/* ==========================================================================
   PAL: I2C
   ========================================================================== */

/**
 * @brief Single I2C_RDWR transfer: register bytes then payload, no STOP
 * between.
 */
static bool ctp_linux_i2c_write(const uint_least8_t addr,
                                const uint_least8_t* const reg_buf,
                                const uint_least8_t reg_buf_len,
                                const uint_least8_t* const data_buf,
                                const uint_least8_t data_buf_len) {
  if ((g_ctp_linux_plat_state.i2c_fd < 0) || (reg_buf == NULL) ||
      (data_buf == NULL) || (reg_buf_len == 0U) || (data_buf_len == 0U)) {
    return false;
  }

  uint16_t total_len =
      (uint16_t)((uint16_t)reg_buf_len + (uint16_t)data_buf_len);

  if (total_len > (uint16_t)CTP_LINUX_I2C_WR_BUF_SIZE) {
    fprintf(stderr, "ctp: i2c write of %u bytes exceeds staging buffer\n",
            (unsigned)total_len);
    return false;
  }

  /* ioctl does not support continous message streams so they must be combined
   * the gt9271 does not support and repeated START or STOP-START between reg
   * and msg */
  uint8_t write_buf[CTP_LINUX_I2C_WR_BUF_SIZE];
  memcpy(write_buf, reg_buf, reg_buf_len);
  memcpy(&write_buf[reg_buf_len], data_buf, data_buf_len);

  struct i2c_msg msg = {
      .addr = addr, .flags = 0, .len = total_len, .buf = write_buf};
  struct i2c_rdwr_ioctl_data xfer = {.msgs = &msg, .nmsgs = 1};

  if (ioctl(g_ctp_linux_plat_state.i2c_fd, I2C_RDWR, &xfer) < 0) {
    fprintf(stderr, "ctp: i2c write failed: %s\n", strerror(errno));
    return false;
  }

  return true;
}

/**
 * @brief Repeated-start read: ADDR+W / register / R-START / ADDR+R / data /
 * STOP.
 */
static bool ctp_linux_i2c_read(const uint_least8_t addr,
                               const uint_least8_t* const tx_reg_buf,
                               const uint_least8_t tx_reg_buf_len,
                               uint_least8_t* const rx_buf,
                               const uint_least8_t rx_len) {
  if ((g_ctp_linux_plat_state.i2c_fd < 0) || (tx_reg_buf == NULL) ||
      (rx_buf == NULL) || (tx_reg_buf_len > CTP_LINUX_REG_ADDR_LEN) ||
      (rx_len == 0U)) {
    return false;
  }

  uint8_t reg_stage[CTP_LINUX_REG_ADDR_LEN];
  memcpy(reg_stage, tx_reg_buf, tx_reg_buf_len);

  struct i2c_msg msgs[2] = {
      {.addr = addr, .flags = 0, .len = tx_reg_buf_len, .buf = reg_stage},
      {.addr = addr, .flags = I2C_M_RD, .len = rx_len, .buf = rx_buf}};
  struct i2c_rdwr_ioctl_data xfer = {.msgs = msgs, .nmsgs = 2};

  if (ioctl(g_ctp_linux_plat_state.i2c_fd, I2C_RDWR, &xfer) < 0) {
    fprintf(stderr, "ctp: i2c read failed: %s\n", strerror(errno));
    return false;
  }

  return true;
}

static void ctp_linux_delay_usec(const uint32_t usec) {
  struct timespec ts;
  struct timespec rem;

  ts.tv_sec = (time_t)(usec / 1000000U);
  ts.tv_nsec = (long)((usec % 1000000U) * 1000U);

  while (nanosleep(&ts, &rem) < 0) {
    ts = rem;
  }
}

/* ==========================================================================
   Driver platform
   ========================================================================== */

const ctp_platform_interface_t g_ctp_plat = {
    .gpio_set_input = ctp_linux_gpio_set_input,
    .gpio_set_output = ctp_linux_gpio_set_output,
    .i2c_write = ctp_linux_i2c_write,
    .i2c_read = ctp_linux_i2c_read,
    .gpio_write = ctp_linux_gpio_write,
    .delay_usec = ctp_linux_delay_usec,
    .pin_reset = CTP_LINUX_RESET_PIN,
    .pin_int = CTP_LINUX_INT_PIN};

/* ==========================================================================
   Transport lifecycle (rig infrastructure, not part of the PAL contract)
   ========================================================================== */

/**
 * @brief Open the i2c device and gpiod chip, then verify pin ownership.
 * @param[in] i2c_device Path to the i2c bus, e.g. "/dev/i2c-1".
 * @param[in] gpiochip Path to the gpio chip, e.g. "/dev/gpiochip0".
 * @retval true on success.
 * @retval false on failure; reason is reported on stderr.
 */
static bool ctp_linux_transport_open(const char* const i2c_device,
                                     const char* const gpiochip) {
  struct gpiod_line_request* probe = NULL;

  if (g_ctp_linux_plat_state.chip != NULL) {
    return true; /* Already open. */
  }

  g_ctp_linux_plat_state.chip = gpiod_chip_open(gpiochip);

  if (g_ctp_linux_plat_state.chip == NULL) {
    fprintf(stderr, "ctp: cannot open %s: %s\n", gpiochip, strerror(errno));
    return false;
  }

  g_ctp_linux_plat_state.i2c_fd = open(i2c_device, O_RDWR | O_CLOEXEC);

  if (g_ctp_linux_plat_state.i2c_fd < 0) {
    fprintf(stderr, "ctp: cannot open %s: %s\n", i2c_device, strerror(errno));
    gpiod_chip_close(g_ctp_linux_plat_state.chip);
    g_ctp_linux_plat_state.chip = NULL;
    return false;
  }

  /* Fail early and legibly if the reset line is already claimed. */
  probe = ctp_linux_request_line(CTP_LINUX_RESET_PIN, true, false);

  if (probe == NULL) {
    fprintf(stderr, "ctp: reset pin %u is unavailable\n",
            (unsigned)CTP_LINUX_RESET_PIN);
    ctp_linux_gpio_set_output(
        (uint16_t)0xFFFFU); /* no-op guard, keeps path explicit */
    close(g_ctp_linux_plat_state.i2c_fd);
    g_ctp_linux_plat_state.i2c_fd = -1;
    gpiod_chip_close(g_ctp_linux_plat_state.chip);
    g_ctp_linux_plat_state.chip = NULL;
    return false;
  }

  gpiod_line_request_release(probe);
  return true;
}

/** @brief Release every line, the i2c descriptor and the chip handle. */
static void ctp_linux_transport_close(void) {
  uint16_t pin;

  for (pin = 0U; pin < (uint16_t)CTP_LINUX_MAX_LINE_OFFSET; pin++) {
    ctp_linux_line_release(pin);
  }

  if (g_ctp_linux_plat_state.i2c_fd >= 0) {
    close(g_ctp_linux_plat_state.i2c_fd);
    g_ctp_linux_plat_state.i2c_fd = -1;
  }

  if (g_ctp_linux_plat_state.chip != NULL) {
    gpiod_chip_close(g_ctp_linux_plat_state.chip);
    g_ctp_linux_plat_state.chip = NULL;
  }
}

/* ==========================================================================
   Application
   ========================================================================== */

static void ctp_linux_on_signal(int signum) {
  (void)signum;
  g_ctp_linux_running = 0;
}

/** @brief No SA_RESTART, so nanosleep returns promptly on Ctrl-C. */
static bool ctp_linux_install_signal_handlers(void) {
  struct sigaction sa;

  (void)memset(&sa, 0, sizeof(sa));
  sa.sa_handler = ctp_linux_on_signal;
  sigemptyset(&sa.sa_mask);
  sa.sa_flags = 0;

  return ((sigaction(SIGINT, &sa, NULL) == 0) &&
          (sigaction(SIGTERM, &sa, NULL) == 0));
}

static void ctp_linux_sleep_no_restart(const uint32_t delay_us) {
  const struct timespec ts = {(time_t)(delay_us / 1000000U),
                              (long)((delay_us % 1000000U) * 1000U)};

  (void)nanosleep(&ts, NULL); /* EINTR is the intended exit path. */
}

static const char* ctp_linux_event_name(const ctp_event_t event) {
  switch (event) {
    case CTP_EVENT_START:
      return "START";
    case CTP_EVENT_MOVE:
      return "MOVE";
    case CTP_EVENT_RELEASE:
      return "RELEASE";
    default:
      return "NONE";
  }
}

static void ctp_linux_print_event(const ctp_touch_t* const pt) {
  printf("       id=%u [%4u,%4u] size=%3u %-7s touched=%u\n",
         (unsigned)pt->track_id, (unsigned)pt->x, (unsigned)pt->y,
         (unsigned)pt->size, ctp_linux_event_name(pt->event),
         (unsigned)pt->is_touched);
}

/**
 * @brief Poll the panel once and drain any pending events.
 * @return false if the driver reported a fault and the loop should stop.
 */
static bool ctp_linux_service(ctp_device_t* const dev, const uint32_t frame) {
  ctp_error_t err;
  ctp_touch_t pt;
  bool has_change = false;

  err = ctp_check_for_change(dev, &has_change);

  if (err != CTP_ERROR_NONE) {
    fprintf(stderr, "ctp_check_for_change: %d\n", (int)err);
    return false;
  }

  if (has_change == false) {
    return true;
  }

  printf("[%6lu] touches=%u large=%u\n", (unsigned long)frame,
         (unsigned)ctp_get_touch_count(dev),
         (unsigned)dev->touch_list.large_detect);

  while (ctp_get_next_event(dev, &pt) == true) {
    ctp_linux_print_event(&pt);
  }

  fflush(stdout);
  return true;
}

static void ctp_linux_print_usage(const char* const prog) {
  printf("usage: %s [i2c_device] [gpiochip]\n", prog);
  printf("       %s [default] [default]\n", prog);
  printf("  i2c_device: %s\n", CTP_LINUX_I2C_DEV_PATH);
  printf("  gpiochip:   %s\n", CTP_LINUX_GPIOCHIP_PATH);
}

int main(int argc, char** argv) {
  const char* const i2c_device = (argc > 1) ? argv[1] : CTP_LINUX_I2C_DEV_PATH;
  const char* const gpiochip = (argc > 2) ? argv[2] : CTP_LINUX_GPIOCHIP_PATH;

  const ctp_config_t ctp_config = {
      .plat = &g_ctp_plat,
      .filter = NULL,
      .config_array = g_ctp_config_800x480,
      .config_array_length = g_ctp_config_800x480_len,
      .isr_counter = NULL, /* NULL selects polling mode. */
      .default_max_touch_points = CTP_MAX_TOUCH_POINTS,
      .use_alt_i2c_addr = false,
      .skip_config_write = true,
  };

  ctp_device_t ctp;
  uint32_t frame = 0;
  ctp_error_t err;

  if (argc > 1 && (strcmp(argv[1], "-h") == 0)) {
    ctp_linux_print_usage(argv[0]);
    return 0;
  }

  printf("CTP driver version: %s\n", CTP_VERSION);

  if (ctp_linux_install_signal_handlers() == false) {
    fprintf(stderr, "ctp: signal handler install failed: %s\n",
            strerror(errno));
    return 1;
  }

  if (ctp_linux_transport_open(i2c_device, gpiochip) == false) {
    return 1;
  }

  err = ctp_initialize(&ctp, &ctp_config);

  if (err != CTP_ERROR_NONE) {
    fprintf(stderr, "ctp_initialize failed: %d\n", (int)err);
    ctp_linux_transport_close();
    return 1;
  }

  printf("initialized\n");
  printf("  address: 0x%02X\n", (unsigned)ctp.i2c_addr);
  printf("  width:   %u\n", (unsigned)ctp.width);
  printf("  height:  %u\n", (unsigned)ctp.height);
  printf("\ntouch the panel (Ctrl+C to exit)\n\n");
  fflush(stdout);

  while (g_ctp_linux_running != 0) {
    if (ctp_linux_service(&ctp, frame) == false) {
      break;
    }

    frame++;
    ctp_linux_sleep_no_restart(CTP_LINUX_POLL_INTERVAL_US);

    /*
     * Optional periodic ESD refresh. Adjust the interval to your application.
     *
     * if ((frame % 500U) == 0U) {
     *     const ctp_error_t esd_err = ctp_esd_refresh(&ctp);
     *     if (esd_err != CTP_ERROR_NONE) {
     *         fprintf(stderr, "ESD refresh failed: %d\n", (int)esd_err);
     *     }
     * }
     */
  }

  printf("\nshutting down\n");
  ctp_linux_transport_close();

  return 0;
}
