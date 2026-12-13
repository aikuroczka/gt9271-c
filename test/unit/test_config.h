/**
 * @file test_config.h
 * @brief Synthetic GT9271 configuration fixture for unit tests.
 *
 * This config is not intended for real hardware. It exists only to exercise
 * config-write and config-verification paths in the driver and mock PAL.
 */

#ifndef CTP_TEST_CONFIG_H
#define CTP_TEST_CONFIG_H

#include <gt9271/ctp_defs.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/** @brief Synthetic GT9271 configuration blob. */
extern const uint_least8_t g_ctp_test_config[CTP_CONFIG_REQUIRED_LEN];

/** @brief Length of the synthetic configuration blob. */
#define CTP_TEST_CONFIG_LENGTH ((uint_least8_t)CTP_CONFIG_REQUIRED_LEN)

#ifdef __cplusplus
}
#endif

#endif /* CTP_TEST_CONFIG_H */
