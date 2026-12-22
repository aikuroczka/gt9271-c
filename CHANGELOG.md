## 1.0.1 (2026-12-22)

### Feat

- **core**: ctp->max_touch_points now also performs zero checks and reasoning documentation added
- **core**: addition of simple pointer equal check for touch equality check

### Fix

- **api**: reinitializing an already initialized device now correctly resets the handler state
- **core**: ISR triggers that had small chance of occurring between isr check and clear are no longer lost
- **api**: fixed return when providing null config

### Refactor

- **core**: removal of redundant checks in ctp_touch
- **core**: removal of unused includes
- **core**: corrected uint used for setting boolean value
- **core**: removal of redundant checks in ctp_hal
- **core**: addition of compiler check for chunked write variables
- **core**: explicit standard lib includes
- **core**: added explicit stdbool include
- **core**: check config checksum functions remove len check, already validated on API entry
- **core**: isr to reg update delay given explicit define
- **core**: enhanced naming for isr interaction functions for accuracy
- **core**: Removed unused macros MISRA Rule 2.5
- **core**: precendence of operators made explicit for ternary operations MISRA Rule 12.1
- **core**: defines get parenthesis and suffix as standard practice
- **core**: removed external linkage for non-externally addressed function MISRA Rule 8.7
- **core**: each translation unit now has proper namespaced naming for all functions MISRA Rule 5.9
- **core**: matching width and essential type, MISRA Rule 10.3 & 10.4
- **core**: missing terminating `else`, MISRA Rule 15.7

## 1.0.0 (2026-12-13)

### Feat

- **api**: addition of function to get vendor id
- **api**: removal of untested key status and addition of large detect function
- **api**: errors given explicit value and removal of unused
- **core**: added i2c error check before fully putting device to sleep for early exit
- **api**: added customizable software touch filter settings, defs are now purely for suggested defaults
- **api**: added skip config which allows contrig write and RAW check to be skipped on init
- **core**: added internal state machine to streamline API function entry checks
- **core**: LCD display size is now derived from config on init and not required to be set in defs
- **core**: init timing enhanced to better match datasheet, includes required ~200msec delay before use
- **core**: RAW check enhanced to now check the entire written config except for certain transient bytes
- **core**: added check to ensure CTP_MAX_TOUCH_POINTS is set within valid range
- **core**: added pre-write checksum check on config data
- **api**: ctp_check_for_change now blocks reads until event buffer is clear to prevent lost event data
- **api**: added esd refresh as per manufacturers documentation
- **core**: added sleep state tracking and clearing of stale state on wake
- **api**: changed isr variable from bool flag to uint8_t counter
- **core**: addition of compile-time checks for default config array and CTP_CONFIG_REQUIRED_LEN
- **api**: added check for all platform functions and pins during initialization

### Fix

- **core**: pending events correctly reset after waking from sleep
- **core**: removed enum return and replaced with bool
- **core**: added missing are_events_pending from device handler
- **core**: corrected implicit conversion
- **core**: fixed ISR logic and validity checks
- **core**: init correctly resets all state variables
- **core**: ctp->touch_list.count properly disregards invalid touches from the count
- **core**: CTP_REG_STATUS bit information now matches datasheet
- **core**: get event now correctly sets is_touched bool for output touch object
- **api**: get and set touch function names corrected to match source code versions
- **api**: added special check for first byte during RAW check
- Fixed default config byte that extended into reserved region

### Refactor

- removed unneeded defines
- stdbool include was intrinsic, made explicit
- **core**: made private an externally unused hal function
- **core**: basic validity check added to config check in hal
- **api**: Removal of default config
- added validate state for getter functions
- added C extern guards to all public api headers for good measure
- renaming of certain error returns for consistency
- commit error for failed ESD check
- **api**: ctp_get_product_id now uses 8bit buffer over 32bit variable to retain ASCII format
- **pal**: removal of unused gpio_read function

### Perf

- **core**: removal of inline for validation functions
- **core**: now avoids pulling in otherwise unused stdlib just for simple function
- switched unnecessary uint16_t variables to proper uint_least8_t
- **core**: ctp_touch_t packing restructured to save 4 bytes, which yields up to 40 bytes in saving within ctp_touch_list_t

## 0.1.1 (2026-11-20)

### Feat

- **api**: addition of version file giving software access to build version

### Fix

- **core**: added a delay after waking the device which is required before communication can be attempted

## 0.2.0 (2026-12-13)

### Feat

- **api**: addition of function to get vendor id
- **api**: removal of untested key status and addition of large detect function
- **api**: errors given explicit value and removal of unused
- **core**: added i2c error check before fully putting device to sleep for early exit
- **api**: added customizable software touch filter settings, defs are now purely for suggested defaults
- **api**: added skip config which allows contrig write and RAW check to be skipped on init
- **core**: added internal state machine to streamline API function entry checks
- **core**: LCD display size is now derived from config on init and not required to be set in defs
- **core**: init timing enhanced to better match datasheet, includes required ~200msec delay before use
- **core**: RAW check enhanced to now check the entire written config except for certain transient bytes
- **core**: added check to ensure CTP_MAX_TOUCH_POINTS is set within valid range
- **core**: added pre-write checksum check on config data
- **api**: ctp_check_for_change now blocks reads until event buffer is clear to prevent lost event data
- **api**: added esd refresh as per manufacturers documentation
- **core**: added sleep state tracking and clearing of stale state on wake
- **api**: changed isr variable from bool flag to uint8_t counter
- **core**: addition of compile-time checks for default config array and CTP_CONFIG_REQUIRED_LEN
- **api**: added check for all platform functions and pins during initialization

### Fix

- **core**: pending events correctly reset after waking from sleep
- **core**: removed enum return and replaced with bool
- **core**: added missing are_events_pending from device handler
- **core**: corrected implicit conversion
- **core**: fixed ISR logic and validity checks
- **core**: init correctly resets all state variables
- **core**: ctp->touch_list.count properly disregards invalid touches from the count
- **core**: CTP_REG_STATUS bit information now matches datasheet
- **core**: get event now correctly sets is_touched bool for output touch object
- **api**: get and set touch function names corrected to match source code versions
- **api**: added special check for first byte during RAW check
- Fixed default config byte that extended into reserved region

### Refactor

- removed unneeded defines
- stdbool include was intrinsic, made explicit
- **core**: made private an externally unused hal function
- **core**: basic validity check added to config check in hal
- **api**: Removal of default config
- added validate state for getter functions
- added C extern guards to all public api headers for good measure
- renaming of certain error returns for consistency
- commit error for failed ESD check
- **api**: ctp_get_product_id now uses 8bit buffer over 32bit variable to retain ASCII format
- **pal**: removal of unused gpio_read function

### Perf

- **core**: removal of inline for validation functions
- **core**: now avoids pulling in otherwise unused stdlib just for simple function
- switched unnecessary uint16_t variables to proper uint_least8_t
- **core**: ctp_touch_t packing restructured to save 4 bytes, which yields up to 40 bytes in saving within ctp_touch_list_t

## 0.1.1 (2026-11-20)

### Feat

- **api**: addition of version file giving software access to build version

### Fix

- **core**: added a delay after waking the device which is required before communication can be attempted
- **core**: coorected comparision between signed and unsigned int in touch logic

## 0.1.0 (2026-11-20)

### Feat

- **api**: Remodeled API to use iterator for event retrieval instead of state probing
- **core**: move from init sanity check using product id to functional verification using RAW for config
- **api**: added CTP_ERROR_COMM_TEST_FAIL as error return to deliniated between I2C failure and test failure

### Fix

- **core**: failure to set is_initilized early enough was resulting in always fail for initialize
- **core**: test_comms will now return exact i2c error before product id value check
- **api**: corrected type mismatch between config_array_length and g_ctp_default_config_len

### Refactor

- **core**: significant changed to primary detection algorithm, addition of private hal module, and documentation
- **core**: touch related functions moved to their own private module for proper deliniation
- **pal**: increased const correctness, documentation, and swap of delay_msec for delay_usec
- **api**: default config type promoted to uint16_t to accomodate edge case config array exceeds 255 bytes
- **api**: platform is moved to bottom of include hierarchy and types will now include it
- **api**: addition of config and adjustments such that ctp does not require any member definitions
- **pal**: remove wake pin definition from platform interface
- **pal**: remove I2C pin definitions from device handler to enforce PAL encapsulation
