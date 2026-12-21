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
 * @file ctp_touch.c
 * @brief Implementation of touch point utility functions.
 * @details This file handles the low-level manipulation and validation of touch
 * data. It ensures that only physically plausible touch points are processed by
 * the driver, effectively acting as a software noise filter for the GT9271
 * hardware.
 */

#include "include/ctp_touch.h"

#include <stddef.h>

static inline uint16_t u16_abs_diff(const uint16_t a, const uint16_t b) {
  return (a > b) ? (a - b) : (b - a);
}

void ctp_touch_clear(ctp_touch_t* const touch) {
  if (touch == NULL) {
    return;
  }

  touch->track_id = 0;
  touch->x = 0;
  touch->y = 0;
  touch->size = 0;
  touch->is_touched = false;
  touch->event = CTP_EVENT_NONE;
}

void ctp_touch_list_clear(ctp_touch_list_t* const touch_list) {
  if (touch_list == NULL) {
    return;
  }

  for (uint_least8_t i = 0; i < CTP_MAX_TOUCH_POINTS; i++) {
    ctp_touch_clear(&touch_list->touch[i]);
  }

  touch_list->count = 0;
  touch_list->large_detect = false;
}

bool ctp_touch_is_valid(const ctp_touch_t* const touch,
                        const ctp_touch_filter_t* const filter,
                        const uint16_t max_x, const uint16_t max_y) {
  if ((touch == NULL) || (filter == NULL)) {
    return false;
  }

  /* IDs must be within the range of our allocated slot array */
  if (touch->track_id >= CTP_MAX_TOUCH_POINTS) {
    return false;
  }

  /* Filter out points with implausible sizes (too small = noise, too large =
   * error) */
  /* min check needs no zero guard: size < 0 is never true for unsigned */
  if ((touch->size < filter->min_touch_size)) {
    return false;
  }
  if ((filter->max_touch_size > 0U) && (touch->size > filter->max_touch_size)) {
    return false;
  }

  /* Ensure coordinates are within the physical boundaries of the screen */
  if (filter->allow_exceed_bounds_touches == false) {
    if ((touch->x > max_x) || (touch->y > max_y)) {
      return false;
    }
  }

  /**
   * GHOST TOUCH FILTER:
   * The GT9271 occasionally reports a touch at (0,0) due to electrical noise
   * or power-on transients. Since it is physically improbable for a user
   * to touch the exact top-left pixel consistently, we reject these as invalid.
   */
  if (filter->allow_origin_touches == false) {
    if ((touch->x == 0U) && (touch->y == 0U)) {
      return false;
    }
  }

  return true;
}

bool ctp_touch_are_equal(const ctp_touch_t* const a, const ctp_touch_t* const b,
                         const ctp_touch_filter_t* const filter) {
  if (a->track_id != b->track_id) {
    return false;
  }

  const uint16_t diff_x = u16_abs_diff(a->x, b->x);
  const uint16_t diff_y = u16_abs_diff(a->y, b->y);
  const uint16_t diff_size = u16_abs_diff(a->size, b->size);

  if ((diff_x > filter->touch_movement_threshold) ||
      (diff_y > filter->touch_movement_threshold)) {
    return false;
  }
  if (diff_size > filter->size_change_threshold) {
    return false;
  }

  return true;
}

void ctp_touch_copy(ctp_touch_t* const dest, const ctp_touch_t* const src) {
  /* Only copy physical properties. State flags (is_touched, event)
     are managed by the driver's state machine in ctp_check_for_change(). */
  dest->track_id = src->track_id;
  dest->x = src->x;
  dest->y = src->y;
  dest->size = src->size;
}
