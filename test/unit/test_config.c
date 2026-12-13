/**
 * @file test_config.c
 * @brief Synthetic GT9271 configuration fixture for unit tests.
 */

#include "test_config.h"

/**
 * @brief Synthetic configuration blob.
 *
 * Layout:
 *   index 0   : Config_Version = 'A'
 *   index 184 : Config_Checksum = 0xBF
 *   index 185 : Config_Fresh = 1
 *
 * All other bytes are zero. This is sufficient for mock-based tests because
 * the driver validates length and checksum, then writes the blob and compares
 * the readback against the same source array.
 */
const uint_least8_t g_ctp_test_config[CTP_CONFIG_REQUIRED_LEN] = {
    [0] = 0x41U,   /* Config_Version: 'A' */
    [184] = 0xBFU, /* Config_Checksum */
    [185] = 0x01U  /* Config_Fresh */
};
