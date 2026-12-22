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
 * @file ctp_touch.h
 * @brief Internal utility functions for touch point manipulation and
 * validation.
 * @details This header provides the logic for managing the lifecycle of a touch
 * event, including noise filtering (validation) and state comparison. These
 * functions are intended for internal use by the driver core and should not be
 * exposed in the public API.
 * @note     This driver assumes the GT9271 assigns dense, zero-based track IDs
 *  (0 .. touch_count-1) and uses them directly as slot indices. Verified
 *  empirically against Rev.00 silicon; not guaranteed by the datasheet.
 *
 * @note Validation policy: ctp handles and their stored member pointers are
 * validated once at the public API boundary (validate_state /
 * validate_plat) and are not re-checked here. Arguments that are
 * addresses of locals, array elements, or struct members are non-NULL
 * by construction and carry no NULL precondition. Only semantically
 * optional values are checked at point of use.
 */

#ifndef CTP_TOUCH_H
#define CTP_TOUCH_H

#include <gt9271/ctp_types.h>
#include <stdbool.h>
#include <stdint.h>

/**
 * @brief Resets a single touch point to its default, inactive state.
 *
 * This function zeros out all coordinate and size data and marks the touch
 * as not active. It is used primarily during initialization or when a
 * release event is processed.
 *
 * @param[out] touch Pointer to the touch point structure to be cleared.
 * @post touch->is_touched will be false and all numeric values set to 0.
 */
void ctp_touch_clear(ctp_touch_t* const touch);

/**
 * @brief Clears the entire list of touch points and resets the active count.
 *
 * Iterates through the full capacity of the touch list and calls
 * @ref ctp_touch_clear() on every slot. This ensures no stale data remains from
 * previous sessions.
 *
 * @param[out] touch_list Pointer to the touch list structure to be cleared.
 * @post touch_list->count will be 0 and all slots will be inactive.
 */
void ctp_touch_list_clear(ctp_touch_list_t* const touch_list);

/**
 * @brief Validates whether a touch point is physically plausible.
 *
 * This function acts as a software noise filter. It rejects points that:
 * 1. Have a track ID outside the supported range.
 * 2. Have a size smaller than what filter settings permits.
 * 3. Fall outside the defined screen boundaries (max_x, max_y) unless filter
 * settings allow out of bounds touches.
 * 4. Report coordinates at exactly (0,0), which is a common failure mode for
 *    noise-induced "ghost touches" on this hardware unless filter settings
 * allow origin touches
 *
 * @param[in] touch Pointer to the touch point to validate.
 * @param[in] filter Pointer to the software filter params
 * @param[in] max_x max valid X value for touch event
 * @param[in] max_y max valid Y value for touch event
 * @return true if the touch point meets all validity criteria; false otherwise.
 */
bool ctp_touch_is_valid(const ctp_touch_t* const touch,
                        const ctp_touch_filter_t* const filter,
                        const uint16_t max_x, const uint16_t max_y);

/**
 * @brief Determines whether two touch points are equivalent within deadbands.
 *
 * Used to detect movement or size changes between polling cycles.
 * A touch is considered equal when the track ID matches and the X, Y, and size
 * deltas all fall within the filter's deadbands. X and Y use
 * touch_movement_threshold; size uses size_change_threshold.
 *
 * @param[in] a Pointer to the first touch point (usually the cached state).
 * @param[in] b Pointer to the second touch point (usually the new hardware
 * read).
 * @param[in] filter Pointer to the software filter params
 * @return true if no changes were detected; false if any value has shifted.
 */
bool ctp_touch_are_equal(const ctp_touch_t* const a, const ctp_touch_t* const b,
                         const ctp_touch_filter_t* const filter);

/**
 * @brief Copies coordinate and size data from one touch point to another.
 *
 * This function performs a shallow copy of the physical properties (ID, X, Y,
 * Size). It does NOT copy state flags such as is_touched or event, as these are
 * managed by the driver's state machine logic in ctp_check_for_change().
 *
 * @param[out] dest Pointer to the destination touch point.
 * @param[in] src Pointer to the source touch point containing new data.
 */
void ctp_touch_copy(ctp_touch_t* const dest, const ctp_touch_t* const src);

#endif  // CTP_TOUCH_H
