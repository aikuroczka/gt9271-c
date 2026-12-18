# GT9271 High-Integrity Touch Driver

[![License](https://img.shields.io/badge/License-Apache%202.0-blue.svg)](LICENSE)
[![Language](https://img.shields.io/badge/Language-C99%2B%20headers%20%2F%20C11%20build-orange.svg)]()
[![Build](https://img.shields.io/badge/Build-CMake-green.svg)]()
[![Tests](https://img.shields.io/badge/Tests-CTest-brightgreen.svg)]()

A hardware-agnostic driver for the Goodix GT9271 10-point capacitive touch controller, designed for embedded systems where reliability, predictability, and portability are critical.

## Overview

The `gt9271_driver` provides a robust interface for interacting with the GT9271 touch panel. The implementation focuses on **high-integrity software engineering**: resilience to hardware noise, portability across MCU families, and clean integration into professional firmware.

**Requires:** a panel-specific configuration blob from your vendor or the Goodix configuration tool. The library ships no panel data.

## Engineering Philosophy

* **Zero Dynamic Allocation** — No `malloc` or `free`. All memory is statically allocated at compile time, eliminating fragmentation and giving deterministic memory usage.

* **Immutability & Memory Safety** — Extensive `const` correctness and avoidance of pointer arithmetic to prevent state corruption and buffer overflows.

* **Strict Typing** — Fixed-width types (`uint16_t`) and "least" types (`uint_least8_t`) maintain compatibility across CPU architectures while minimizing program size for each target.

* **Hardware Agnosticism (PAL)** — The driver is decoupled from hardware via a **Platform Abstraction Layer**. Porting to a new MCU requires implementing six callbacks for I2C and GPIO.

* **Event-Driven Architecture** — Users receive `START`, `MOVE`, and `RELEASE` events through an iterator API rather than polling registers directly.

* **Defensive State Management** — Every API entry point validates inputs and device state. An explicit state machine (`UNINITIALIZED` → `READY` ↔ `ASLEEP`) gates all operations.

* **Reentrant** — No mutable static or global data. Multiple device instances operate concurrently without state corruption.

## Verified Platforms

The driver and its reference PAL implementations have been built and
empirically verified against real GT9271 panels on:

| Platform | Transport | Interrupt | Example |
|---|---|---|---|
| TI C2000 TMS320F28379D (LaunchPad XL v2.0) | On-chip I2C-A master, blocking polling PAL, 400 kHz | XINT2, falling edge | `examples/c2000/c2000_basic.c` |
| Raspberry Pi 5 (Linux) | libgpiod v2 + i2c-dev `I2C_RDWR` | polled service loop | `examples/linux_basic.c` |
| Arduino | Wire library @ 400 kHz, chunked transfers | `attachInterrupt`, FALLING | `examples/arduino_basic.cpp` |

## Configuration Blob

The GT9271 requires a calibration blob written to its config registers before operation. This blob contains panel-specific resolution, touch thresholds, drive/sense channel mappings, and frequency settings.

**The library does not provide a default blob.** Every panel needs its own. Obtain one from your module vendor or generate it with the Goodix configuration tool.

The blob must be exactly 186 bytes (`CTP_CONFIG_REQUIRED_LEN`) with a valid checksum at byte 184. The driver validates the checksum before writing and verifies the write with a full readback.

See `examples/reference_config/` for a complete 800×480 panel configuration as a starting template.

If your panel is factory-programmed and you want to skip the write, set `.skip_config_write = true` in the config struct.

## Quick Start

### Integration

* Add `include/` and `src/` to your project.
* With CMake: `add_subdirectory()` then link `gt9271`.
* With PlatformIO: add to `lib_deps` as `GT9271 = git+URL_TO_REPO`.

### Basic Usage

```c
#include <gt9271/ctp.h>

/* --- ISR counter (optional; set isr_counter to NULL for polling mode) --- */

static volatile uint_least8_t g_ctp_isr_counter = 0;

static void ctp_interrupt_handler(void)
{
    g_ctp_isr_counter++;
}

/* --- PAL implementation --- */

const ctp_platform_interface_t my_plat = {
    .gpio_set_input  = my_gpio_set_input,
    .gpio_set_output = my_gpio_set_output,
    .i2c_write       = my_i2c_write,
    .i2c_read        = my_i2c_read,
    .gpio_write      = my_gpio_write,
    .delay_usec      = my_delay_us,
    .pin_reset       = TOUCH_RESET_PIN,
    .pin_int         = TOUCH_INT_PIN
};

/* --- Panel config (from your vendor or the Goodix tool) --- */

extern const uint_least8_t my_panel_config[CTP_CONFIG_REQUIRED_LEN];

const ctp_config_t my_config = {
    .plat                     = &my_plat,
    .config_array             = my_panel_config,
    .config_array_length      = CTP_CONFIG_REQUIRED_LEN,
    .isr_counter              = &g_ctp_isr_counter,
    .default_max_touch_points = 5,
    .use_alt_i2c_addr         = false,
    .skip_config_write        = false,
    .filter                   = NULL   /* NULL = compile-time defaults */
};

static ctp_device_t g_ctp;

/* --- Init --- */

void app_init(void)
{
    ctp_error_t err = ctp_initialize(&g_ctp, &my_config);

    if (err != CTP_ERROR_NONE) {
        /* Inspect err to distinguish hardware from configuration faults */
        return;
    }

    /* Attach the interrupt only after init completes */
    platform_attach_interrupt(TOUCH_INT_PIN, ctp_interrupt_handler);
}

/* --- Poll --- */

void app_poll(void)
{
    bool changed = false;
    ctp_error_t err = ctp_check_for_change(&g_ctp, &changed);

    if (err != CTP_ERROR_NONE) {
        /* CTP_ERROR_EVENTS_PENDING means the previous event batch
         * was not fully drained. Call ctp_get_next_event() until it
         * returns false, or discard with ctp_clear_all_events(). */
        return;
    }

    if (changed) {
        ctp_touch_t pt;

        /* The loop drains all events and clears the pending flag */
        while (ctp_get_next_event(&g_ctp, &pt)) {
            handle_touch(&pt);
        }
    }
}
```

### Custom Software Filter

Pass `NULL` for `.filter` to use compile-time defaults, or supply your own:

```c
const ctp_touch_filter_t my_filter = {
    .max_touch_size             = 100,
    .min_touch_size             = 5,
    .touch_movement_threshold   = 5,
    .size_change_threshold      = 3,
    .allow_origin_touches       = false,
    .allow_exceed_bounds_touches = false
};
```

Set any threshold to `0` to disable that specific check. Set the `allow_*` flags to `true` to accept touches the defaults would reject.

### Power Management

```c
ctp_enter_sleep(&g_ctp);   /* Blocks ~2ms, sets state to ASLEEP */
ctp_exit_sleep(&g_ctp);    /* Blocks ~63ms, clears stale state */
```

API calls that require the `READY` state return `CTP_ERROR_IS_ASLEEP` while asleep. Calls that require `ASLEEP` return `CTP_ERROR_IS_NOT_ASLEEP` otherwise.

### Maintenance

```c
ctp_esd_refresh(&g_ctp);   /* Write and verify the ESD protection register */
```

Call periodically during operation. The datasheet does not specify an interval; every few seconds is a reasonable starting point.

## API Surface

| Function | Purpose |
|---|---|
| `ctp_initialize` | Reset, address select, config write + verify, read panel resolution |
| `ctp_check_for_change` | Poll for new touch data; blocks if events are unconsumed |
| `ctp_get_next_event` | Iterate pending events; returns `false` when drained |
| `ctp_clear_all_events` | Discard pending events without resetting state |
| `ctp_get_touch_count` | Number of valid active touches from the last poll |
| `ctp_set_number_of_touch_points` | Adjust the software tracking limit |
| `ctp_enter_sleep` / `ctp_exit_sleep` | Power management with state tracking |
| `ctp_esd_refresh` | Refresh ESD protection |
| `ctp_get_product_id` | Read the 4-byte ASCII product ID |
| `ctp_get_firmware_version` | Read the firmware version word |

## Testing

Three test targets run on the host with a mock PAL which do not require any hardware.

| Target | Purpose |
|---|---|
| `ctp_unit_tests` | State machine, event lifecycle, config validation, filter behavior, sleep transitions |
| `ctp_c99_header_test` | Verifies public headers compile under C99 |
| `ctp_cpp_header_test` | Verifies public headers are consumable from C++ with correct linkage |

```bash
cmake -S . -B build -DGT9271_BUILD_TESTS=ON
cmake --build build -j
ctest --test-dir build --output-on-failure
```

## Memory Footprint

`ctp_device_t` is approximately 250 bytes with the default configuration (120 bytes touch list, 80 bytes receive buffer, remainder overhead).

Reduce `CTP_MAX_TOUCH_POINTS` in `include/gt9271/ctp_defs.h` to shrink the struct proportionally. Setting it to 5 cuts roughly 100 bytes. Note that the hardware still reports up to 10 touches; reducing this limit discards the extras.

## Known Issues

* **Public device handle.** The handle is exposed rather than opaque, favoring ease of use over encapsulation. Do not modify internal fields; doing so bypasses state validation. `ctp_initialize` overwrites all fields, so reusing a dirty handle is safe, but manual writes between calls are not. Reading `width`, `height`, and `i2c_addr` is safe; other fields may be stale until the next poll.

* **Config lifetime.** After `ctp_initialize` returns, `config->plat` and `config->isr_counter` must remain valid for the device lifetime. File-scope or static storage satisfies this. A stack-allocated config in a `setup`/`loop` pattern leaves dangling pointers.

* **Polling rate and event fidelity.** The GT9271 scans at 7–20 ms. Polling slower than that increases the chance of missing a touch-release-retouch cycle between polls, which the driver will report as a `MOVE` rather than `RELEASE` + `START`. This is inherent to sampling and not a driver defect.

* **Fixed-width type availability.** Byte-sized quantities use
  `uint_least8_t` so the driver builds on 8-bit targets whose `stdint.h` lacks `uint8_t`. Larger quantities still rely on `uint16_t`, `uint32_t`, and `uint64_t`. Targets whose toolchain does not provide these types (or a compatible shim) will not compile as-is; provide a `stdint`-compatible header. Considering adapting for full compatibility in later version.

## Build System

CMake with a provided build script:

```bash
./build.sh          # Full verification: strict warnings + tests
./build.sh OFF      # Library only, skip tests
```

The script performs a clean build every invocation. It enables `GT9271_STRICT_WARNINGS` by default.

### Compiler Warnings

The library builds with an extensive warning set including `-Wconversion`, `-Wsign-conversion`, `-Wcast-qual`, `-Wswitch-enum`, and `-Wvla`. These are applied `PRIVATE` to the library target and never propagate to consumers.

## Documentation

Full API documentation is generated via Doxygen. Run `doxygen Doxyfile` and open `docs/html/index.html`.

## License

Apache License 2.0. See [LICENSE](LICENSE).