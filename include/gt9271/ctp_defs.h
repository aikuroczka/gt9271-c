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
 * @file ctp_defs.h
 * @brief Global constants and hardware limits for the GT9271 driver.
 * @details This file contains the fixed constraints of the GT9271 hardware,
 * software-defined max touch point setting, and default software tuning
 * parameters used for noise filtering.
 *
 * @warning Modifying values in the HARDWARE CONSTANTS section will likely
 * break driver functionality. Only modify values in the USER ADJUSTABLE and
 * TUNING HEURISTICS sections if you understand the implications.
 */

#ifndef CTP_DEFS_H
#define CTP_DEFS_H

#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

/* ==========================================================================
   TUNING HEURISTICS
   ========================================================================== */

/**
 * @brief Default maximum touch size for software filter
 */
#define CTP_DEFAULT_MAX_TOUCH_SIZE (100U)

/**
 * @brief Default minimum touch size for software filter
 */
#define CTP_DEFAULT_MIN_TOUCH_SIZE (5U)

/**
 * @brief Default movement deadband threshold for software filter
 */
#define CTP_DEFAULT_TOUCH_MOVEMENT_THRESHOLD (5U)

/**
 * @brief Default size deadband threshold for software filter
 */
#define CTP_DEFAULT_SIZE_CHANGE_THRESHOLD (3U)

/**
 * @brief Default boolean to allow touches at (0,0) for software filter
 */
#define CTP_DEFAULT_ALLOW_ORIGIN_TOUCHES (false)

/**
 * @brief Default boolean to allow touches > (width,height) for software filter
 */
#define CTP_DEFAULT_ALLOW_EXCEED_BOUNDS (false)

/* ==========================================================================
   HARDWARE CONSTANTS (Fixed by GT9271 Specification)
   ========================================================================== */

/** @brief Maximum number of simultaneous touch points supported by the
 * hardware.
 *  @details This is a fixed hardware constraint of the GT9271. The driver
 * always reads and tracks up to this many touches. Do not reduce this value
 * unless you understand that touches beyond this limit will be lost.
 */
#define CTP_MAX_TOUCH_POINTS (10U)

/** @brief Required configuration length based on register range 0x8047 to
 * 0x8100.
 * @warning Do not change this value
 */
#define CTP_CONFIG_REQUIRED_LEN (186U)

/** @brief Size in bytes of a single touch point record in the status registers.
 * @warning Do not change this value.
 */
#define CTP_BYTES_PER_TOUCH (8U)

/** @brief Total buffer size required to read all possible touch points.
 * @warning Do not change this value.
 */
#define CTP_MAX_TOUCH_DATA_BYTES (CTP_MAX_TOUCH_POINTS * CTP_BYTES_PER_TOUCH)

#ifdef __cplusplus
}
#endif

#endif /* CTP_DEFS_H */
