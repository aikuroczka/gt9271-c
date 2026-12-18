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
 * @file c2000_basic.c
 * @brief Basic integration example for the GT9271 driver on C2000
 * (TMS320F28379D) using the C2000 LaunchPad XL Ver2.0.
 * @details Single-file rig: PAL over the C2000 GPIO API plus the on-chip I2C-A
 *          hardware master in fully blocking (polling) mode, then the touch
 *          loop. No I2C interrupts are used; every transfer completes inside
 *          the PAL call, so the caller owns its buffers for the entire
 * exchange. Interrupt is provided for ctp_int pin so no polling is required.
 *
 * Wiring:
 * Board supplied with 3.3V at pin 1 on J1, GND connected to supply from Pin 22
 * on J3 PIN_CTP_RESET - GPIO0 - connect to Pin 40 on J4 - 10kOhm External
 * pullup to 3.3V PIN_CTP_INTERRUPT - GPIO1 - connect to Pin 39 on J4 - must NOT
 * have a pull-up PIN_CTP_I2C_SDA - GPIO104/I2CA - connect to Pin 10 on J1
 * - 4.7k-10kOhm external pull-up PIN_CTP_I2C_SCL - GPIO105/I2CA - connect to
 * Pin 9 on J1 - 4.7k-10kOhm external pull-up PIN_LAUNCH_LED2 - GPIO31 - Build
 * into dev board @ D2, no wiring required, active low
 *
 * Predefined Symbols
 * CPU1
 * _LAUNCHXL_F28379D
 *
 */

#include <gt9271/../../examples/reference_config/reference_config_800x480.h>
#include <gt9271/ctp.h>
#include <gt9271/ctp_defs.h>
#include <gt9271/ctp_version.h>

#include "F28x_Project.h"

/* ==========================================================================
   Hardware configuration
   ========================================================================== */

#define PIN_CTP_RESET (0U)
#define PIN_CTP_INTERRUPT (1U)
#define PIN_CTP_I2C_SDA (104U)
#define PIN_CTP_I2C_SCL (105U)
#define PIN_LAUNCH_LED2 (31U)

#define CTP_GPIO_MUX_GPIO (0U)

/*
 * I2C function mux number for the pins SDA(104) and SCL(105)
 * If the pin numbers change, this mux value must be checked in the
 * technical reference manual (SPRUHM8K) §8.7.1 - GPIO Muxing
 */
#define CTP_GPIO_MUX_I2C (1U)

/*
 * I2C-A module programming. PSC/CLKL/CLKH are the C2000Ware example values for
 * a 200 MHz SYSCLKOUT, which lands the module clock at 200/(16+1) = 11.8 MHz,
 * inside the required 7-12 MHz window. Recompute them if the clock tree or the
 * bus speed changes.
 */
#define CTP_C2000_I2C_PRESCALE (16U)
#define CTP_C2000_I2C_CLKL (10U) /* Must be non-zero. */
#define CTP_C2000_I2C_CLKH (5U)  /* Must be non-zero. */

#define CTP_C2000_I2C_MDR_RESET \
  (0x0020U) /* Out of reset, stop when suspended.  */
#define CTP_C2000_I2C_MDR_TX_STOP \
  (0x6E20U) /* Master transmit, START then STOP.    */
#define CTP_C2000_I2C_MDR_TX_NOSTOP \
  (0x2620U) /* Master transmit, no STOP.            */
#define CTP_C2000_I2C_MDR_RESTART_RX \
  (0x2C20U)                          /* Master receive after restart.        */
#define CTP_C2000_I2C_FFTX (0x6000U) /* FIFO mode, TX FIFO enabled. */
#define CTP_C2000_I2C_FFRX (0x2040U) /* RX FIFO enabled, RXFFINT cleared. */

#define CTP_C2000_REG_ADDR_LEN (2U) /* GT9271 register address is 16-bit. */
#define CTP_C2000_I2C_MAX_XFER \
  (255U) /* Treated as an 8-bit I2CCNT counter.   */

#define CTP_C2000_I2C_FIFO_DEPTH (16U)
#define CTP_C2000_I2C_FIFO_SHIFT (8U)
#define CTP_C2000_I2C_FIFO_MASK (0x1FU << CTP_C2000_I2C_FIFO_SHIFT)

#define CTP_C2000_I2C_STOP_SPINS (1000U)
#define CTP_C2000_I2C_TIMEOUT_SPINS (50000U)
#define CTP_C2000_I2C_TIMEOUT_PER_BYTE (2000U)

#define CTP_C2000_POLL_INTERVAL_US (10000U)
#define CTP_C2000_RETRY_BLINK_US (200000U)
#define CTP_C2000_FAULT_BLINK_US (60000U)

/* ==========================================================================
   Global state
   ========================================================================== */

static ctp_device_t g_ctp;

/* Incremented by the touch INT service routine and provided to config */
static volatile uint_least8_t g_ctp_isr_counter;

/* ==========================================================================
   PAL: GPIO
   ========================================================================== */

/**
 * @brief Configure a pin as a high-impedance input.
 * @details No pull-up/down: the GT9271 actively drives INT and the PAL
 *          contract forbids a pull-up on that line.
 */
static void ctp_c2000_gpio_set_input(const uint16_t pin) {
  GPIO_SetupPinOptions(pin, GPIO_INPUT, GPIO_ASYNC);
}

/**
 * @brief Configure a pin as a push-pull output.
 * @details RST is pulled up externally by the panel board.
 */
static void ctp_c2000_gpio_set_output(const uint16_t pin) {
  GPIO_SetupPinOptions(pin, GPIO_OUTPUT, GPIO_PUSHPULL);
}

static void ctp_c2000_gpio_write(const uint16_t pin, const bool state) {
  GPIO_WritePin(pin, state);
}

static void ctp_c2000_delay_usec(const uint32_t usec) { DELAY_US(usec); }

/* ==========================================================================
   PAL: on-chip I2C master (hardware, I2C-A), blocking/polling
   ========================================================================== */

/**
 * @brief Reset the module after a timeout so the next transfer starts clean.
 */
static void ctp_c2000_i2c_abort(void) {
  I2caRegs.I2CMDR.bit.IRS = 0U;
  DELAY_US(100U);
  I2caRegs.I2CMDR.bit.IRS = 1U;
  I2caRegs.I2CMDR.bit.STP = 0U;
}

/**
 * @brief If the slave NACKed, release the bus and clear the flag.
 * @retval true when a NACK was consumed; the caller must fail the transfer.
 */
static bool ctp_c2000_i2c_nack_pending(void) {
  if (I2caRegs.I2CSTR.bit.NACK == 1U) {
    I2caRegs.I2CMDR.bit.STP = 1U;
    I2caRegs.I2CSTR.all = I2C_CLR_NACK_BIT;
    return true;
  }

  return false;
}

/**
 * @brief Block until the TX FIFO has room for one byte.
 * @retval true when space is available; false on timeout.
 */
static bool ctp_c2000_i2c_tx_room(void) {
  uint16_t spins = 0U;

  while (((I2caRegs.I2CFFTX.all & CTP_C2000_I2C_FIFO_MASK) >>
          CTP_C2000_I2C_FIFO_SHIFT) >= CTP_C2000_I2C_FIFO_DEPTH) {
    if (spins++ >= CTP_C2000_I2C_STOP_SPINS) {
      return false;
    }
  }

  return true;
}

/**
 * @brief Block until the commanded STOP completes (hardware clears STP).
 * @param[in] limit Spin budget scaled to the transfer size.
 * @retval true when the STOP was observed; false on NACK or timeout.
 */
static bool ctp_c2000_i2c_wait_stop(const uint32_t limit) {
  uint32_t spins = 0U;

  while (I2caRegs.I2CMDR.bit.STP == 1U) {
    if (ctp_c2000_i2c_nack_pending() == true) {
      return false;
    }

    if (spins++ >= limit) {
      ctp_c2000_i2c_abort();
      return false;
    }

    DELAY_US(1U);
  }

  return true;
}

/**
 * @brief True when the module is idle and safe to start a new transfer.
 * @details STP is cleared by hardware only after the STOP of the previous
 *          message; waiting briefly here keeps back-to-back transfers from
 *          tripping on the tail of the prior STOP.
 */
static bool ctp_c2000_i2c_bus_ready(void) {
  uint16_t spins = 0U;

  while ((I2caRegs.I2CMDR.bit.STP == 1U) &&
         (spins < CTP_C2000_I2C_STOP_SPINS)) {
    spins++;
    DELAY_US(1U);
  }

  if (I2caRegs.I2CMDR.bit.STP == 1U) {
    return false;
  }

  return (I2caRegs.I2CSTR.bit.BB == 0U);
}

/**
 * @brief Initialize the I2C-A module. No interrupt sources are enabled.
 */
static void ctp_c2000_i2c_init(void) {
  I2caRegs.I2CSAR.all = 0x0000U; /* Overwritten per transfer. */
  I2caRegs.I2CPSC.all = CTP_C2000_I2C_PRESCALE;
  I2caRegs.I2CCLKL = CTP_C2000_I2C_CLKL;
  I2caRegs.I2CCLKH = CTP_C2000_I2C_CLKH;

  I2caRegs.I2CIER.all = 0x0000U; /* Blocking PAL: no interrupt sources. */
  I2caRegs.I2CMDR.all = CTP_C2000_I2C_MDR_RESET;
  I2caRegs.I2CFFTX.all = CTP_C2000_I2C_FFTX;
  I2caRegs.I2CFFRX.all = CTP_C2000_I2C_FFRX;
}

/**
 * @brief Blocking PAL write: 16-bit register header then payload, one transfer.
 * @details Pre-fills the 16-deep TX FIFO, issues START+STOP, then tops the
 *          FIFO up under flow control so clocked bytes always equal I2CCNT.
 *          Transfers are bounded well below the I2CCNT range; no chunking.
 */
static bool ctp_c2000_i2c_write(const uint_least8_t addr,
                                const uint_least8_t* const reg_buf,
                                const uint_least8_t reg_buf_len,
                                const uint_least8_t* const data_buf,
                                const uint_least8_t data_buf_len) {
  if ((reg_buf == NULL) || (data_buf == NULL)) {
    return false;
  }

  if ((reg_buf_len != CTP_C2000_REG_ADDR_LEN) || (data_buf_len == 0U) ||
      (data_buf_len > (CTP_C2000_I2C_MAX_XFER - CTP_C2000_REG_ADDR_LEN))) {
    return false;
  }

  if (ctp_c2000_i2c_bus_ready() == false) {
    return false;
  }

  uint16_t total_len =
      (uint16_t)(CTP_C2000_REG_ADDR_LEN + (uint16_t)data_buf_len);
  uint16_t prefills = (total_len < CTP_C2000_I2C_FIFO_DEPTH)
                          ? total_len
                          : CTP_C2000_I2C_FIFO_DEPTH;

  I2caRegs.I2CSAR.all = (uint16_t)addr;
  I2caRegs.I2CCNT = (uint16_t)total_len;

  /* Fill what fits before START so the engine never idles on an empty FIFO. */
  I2caRegs.I2CDXR.all = (uint16_t)reg_buf[0];
  I2caRegs.I2CDXR.all = (uint16_t)reg_buf[1];
  for (uint16_t i = CTP_C2000_REG_ADDR_LEN; i < prefills; i++) {
    I2caRegs.I2CDXR.all = (uint16_t)data_buf[i - CTP_C2000_REG_ADDR_LEN];
  }

  I2caRegs.I2CMDR.all = CTP_C2000_I2C_MDR_TX_STOP;

  /* Top up under flow control while the engine clocks bytes out. */
  for (uint16_t i = prefills; i < total_len; i++) {
    if (ctp_c2000_i2c_nack_pending() == true) {
      return false;
    }

    if (ctp_c2000_i2c_tx_room() == false) {
      ctp_c2000_i2c_abort();
      return false;
    }

    I2caRegs.I2CDXR.all = (uint16_t)data_buf[i - CTP_C2000_REG_ADDR_LEN];
  }

  uint32_t limit = CTP_C2000_I2C_TIMEOUT_SPINS +
                   ((uint32_t)data_buf_len * CTP_C2000_I2C_TIMEOUT_PER_BYTE);

  return ctp_c2000_i2c_wait_stop(limit);
}

/**
 * @brief Blocking PAL read: register header, restart, payload drained live.
 * @details Replaces the ARDY/SCD interrupt handshake with status polling and
 *          empties the RX FIFO as bytes land, so a read longer than the FIFO
 *          cannot overflow and the caller's buffer is never touched after
 *          return.
 */
static bool ctp_c2000_i2c_read(const uint_least8_t addr,
                               const uint_least8_t* const tx_reg_buf,
                               const uint_least8_t tx_reg_buf_len,
                               uint_least8_t* const rx_buf,
                               const uint_least8_t rx_len) {
  if ((tx_reg_buf == NULL) || (rx_buf == NULL)) {
    return false;
  }

  if ((tx_reg_buf_len != CTP_C2000_REG_ADDR_LEN) || (rx_len == 0U) ||
      (rx_len > CTP_C2000_I2C_MAX_XFER)) {
    return false;
  }

  if (ctp_c2000_i2c_bus_ready() == false) {
    return false;
  }

  uint32_t limit = CTP_C2000_I2C_TIMEOUT_SPINS +
                   ((uint32_t)rx_len * CTP_C2000_I2C_TIMEOUT_PER_BYTE);

  /* Phase 1: header as master transmitter, no STOP. */
  I2caRegs.I2CSAR.all = (uint16_t)addr;
  I2caRegs.I2CCNT = (uint16_t)tx_reg_buf_len;
  for (uint_least8_t i = 0U; i < tx_reg_buf_len; i++) {
    I2caRegs.I2CDXR.all = (uint16_t)tx_reg_buf[i];
  }
  I2caRegs.I2CMDR.all = CTP_C2000_I2C_MDR_TX_NOSTOP;

  /* A fresh I2CMDR write clears ARDY on this module; this wait mirrors the
   * ARDY interrupt the vendor example uses to detect header acceptance. */
  uint32_t spins = 0U;
  while ((I2caRegs.I2CSTR.bit.ARDY == 0U) && (I2caRegs.I2CSTR.bit.NACK == 0U)) {
    if (spins++ >= limit) {
      ctp_c2000_i2c_abort();
      return false;
    }

    DELAY_US(1U);
  }

  if (ctp_c2000_i2c_nack_pending() == true) {
    return false;
  }

  /* Phase 2: restart into receive; drain the RX FIFO as it fills. */
  I2caRegs.I2CCNT = (uint16_t)rx_len;
  I2caRegs.I2CMDR.all = CTP_C2000_I2C_MDR_RESTART_RX;

  spins = 0U;
  uint_least8_t got = 0U;
  while (got < rx_len) {
    if (ctp_c2000_i2c_nack_pending() == true) {
      return false;
    }

    if ((I2caRegs.I2CFFRX.all & CTP_C2000_I2C_FIFO_MASK) != 0U) {
      rx_buf[got] = (uint_least8_t)(I2caRegs.I2CDRR.all & 0x00FFU);
      got++;
    } else if (spins++ >= limit) {
      ctp_c2000_i2c_abort();
      return false;
    } else {
      DELAY_US(1U);
    }
  }

  /* Phase 3: wait for the commanded STOP to complete. */
  return ctp_c2000_i2c_wait_stop(limit);
}

/* ==========================================================================
   Driver configuration
   ========================================================================== */

const ctp_platform_interface_t g_ctp_plat = {
    .gpio_set_input = ctp_c2000_gpio_set_input,
    .gpio_set_output = ctp_c2000_gpio_set_output,
    .i2c_write = ctp_c2000_i2c_write,
    .i2c_read = ctp_c2000_i2c_read,
    .gpio_write = ctp_c2000_gpio_write,
    .delay_usec = ctp_c2000_delay_usec,
    .pin_reset = PIN_CTP_RESET,
    .pin_int = PIN_CTP_INTERRUPT};

const ctp_config_t g_ctp_config = {
    .plat = &g_ctp_plat,
    .filter = NULL,
    .config_array = g_ctp_config_800x480,
    .config_array_length = CTP_CONFIG_REQUIRED_LEN,
    .isr_counter = &g_ctp_isr_counter,
    .default_max_touch_points = CTP_MAX_TOUCH_POINTS,
    .use_alt_i2c_addr = false,
    .skip_config_write = false};

/**
 * @brief Touch-interrupt service routine.
 */
__interrupt void ctp_c2000_interrupt_handler(void) {
  g_ctp_isr_counter++;
  PieCtrlRegs.PIEACK.all = PIEACK_GROUP1; /* XINT2 is group 1, INT5. */
}

/* ==========================================================================
   Application
   ========================================================================== */

static void ctp_c2000_configure_pins(void) {
  GPIO_SetupPinMux(PIN_LAUNCH_LED2, GPIO_MUX_CPU1, CTP_GPIO_MUX_GPIO);
  GPIO_SetupPinMux(PIN_CTP_RESET, GPIO_MUX_CPU1, CTP_GPIO_MUX_GPIO);
  GPIO_SetupPinMux(PIN_CTP_INTERRUPT, GPIO_MUX_CPU1, CTP_GPIO_MUX_GPIO);
  GPIO_SetupPinMux(PIN_CTP_I2C_SDA, GPIO_MUX_CPU1, CTP_GPIO_MUX_I2C);
  GPIO_SetupPinMux(PIN_CTP_I2C_SCL, GPIO_MUX_CPU1, CTP_GPIO_MUX_I2C);

  /* Open-drain plus external pull-ups; the peripheral takes over direction. */
  GPIO_SetupPinOptions(PIN_LAUNCH_LED2, GPIO_OUTPUT, GPIO_PUSHPULL);

  GPIO_WritePin(PIN_LAUNCH_LED2, 1U); /* LED off (active low). */
  GPIO_WritePin(PIN_CTP_RESET, 1U);
}

static void ctp_c2000_configure_xint(void) {
  /* Vector before the source can fire. */
  EALLOW;
  PieVectTable.XINT2_INT = &ctp_c2000_interrupt_handler;
  EDIS;

  /* GPIO1 -> XINT2 input */
  GPIO_SetupXINT2Gpio(PIN_CTP_INTERRUPT);
  GpioCtrlRegs.GPAQSEL1.bit.GPIO1 = 2U;      /* XINT2: 6-sample qual. */
  GpioCtrlRegs.GPACTRL.bit.QUALPRD0 = 0xFFU; /* 510*SYSCLKOUT per sample. */
  XintRegs.XINT2CR.bit.POLARITY = 0U;        /* Falling edge: INT active low. */
  XintRegs.XINT2CR.bit.ENABLE = 1U;

  PieCtrlRegs.PIEIER1.bit.INTx5 = 1U; /* XINT2 = group 1, INT5. */
  IER |= M_INT1;
}

static void ctp_c2000_led_blink_once(const uint32_t on_us) {
  GPIO_WritePin(PIN_LAUNCH_LED2, 0U);
  DELAY_US(on_us);
  GPIO_WritePin(PIN_LAUNCH_LED2, 1U);
}

/** @brief Fault indication for a rig with no console: fast blink forever. */
static void ctp_c2000_fault_blink(void) {
  for (;;) {
    ctp_c2000_led_blink_once(CTP_C2000_FAULT_BLINK_US);
  }
}

/** @brief Bring the panel up, retrying until the bus answers. */
static void ctp_c2000_initialize_or_retry(void) {
  ctp_error_t err;

  for (;;) {
    err = ctp_initialize(&g_ctp, &g_ctp_config);

    if (err == CTP_ERROR_NONE) {
      return;
    }

    /*
     * No console on this rig, so a slow blink reports that the retry loop
     * is alive. Log (int)err here if an SCI/printf transport is wired up.
     */
    ctp_c2000_led_blink_once(CTP_C2000_RETRY_BLINK_US);
  }
}

/**
 * @brief Poll the panel once and drain any pending events.
 * @return false if the driver reported a fault and the loop should stop.
 */
static bool ctp_c2000_service(ctp_device_t* const dev) {
  ctp_error_t err;
  ctp_touch_t pt;
  bool has_change = false;
  bool saw_event = false;

  err = ctp_check_for_change(dev, &has_change);

  if (err != CTP_ERROR_NONE) {
    /* A transport fault is not recoverable from inside the loop. */
    return false;
  }

  if (has_change == false) {
    return true;
  }

  while (ctp_get_next_event(dev, &pt) == true) {
    saw_event = true;

    /*
     * Hook point for output: this is where coordinates would go to SCI,
     * CAN or a host link.
     */
    (void)pt.track_id;
    (void)pt.x;
    (void)pt.y;
    (void)pt.size;
    (void)pt.event;
    (void)pt.is_touched;
  }

  if (saw_event == true) {
    /* Toggle the LED once per event batch so activity is visible. */
    static bool led_on = false;

    led_on = !led_on;
    GPIO_WritePin(PIN_LAUNCH_LED2, (led_on == true) ? 0U : 1U);
  }

  return true;
}

void main(void) {
  /* Step 1: clocks, watchdog, peripheral clocks. */
  InitSysCtrl();

  /* Step 2: pin mux and safe defaults. */
  InitGpio();
  ctp_c2000_configure_pins();

  /* Step 3: interrupts off while the vector table is rebuilt.
   * PIE/CPU interrupt path for the XINT2 touch interrupt; the I2C PAL itself
   * uses none.*/
  DINT;
  InitPieCtrl();
  IER = 0x0000;
  IFR = 0x0000;
  InitPieVectTable();

  /* Step 4: peripherals. */
  ctp_c2000_i2c_init();

  ctp_c2000_configure_xint();

  EINT;
  ERTM;

  /* Step 5: bring the panel up, retrying until the bus answers. */
  ctp_c2000_initialize_or_retry();

  /* Step 6: idle loop. */
  for (;;) {
    if (ctp_c2000_service(&g_ctp) == false) {
      ctp_c2000_fault_blink();
    }

    DELAY_US(CTP_C2000_POLL_INTERVAL_US);
  }
}
