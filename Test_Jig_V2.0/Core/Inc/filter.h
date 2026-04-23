#ifndef FILTER_H_
#define FILTER_H_

/**
 * @file filter.h
 * @brief Integer-based digital filters used for sensor data smoothing.
 *
 * This module implements small, deterministic filters that are suitable for
 * safety related embedded code as required by IEC 62304. All functions are
 * reentrant and free from dynamic memory allocations.
 */

#include <stdint.h>

/** Length of the moving-average window. */
#define MA_LENGTH   16U          /* change to 8, 32 … as needed */

/**
 * @brief Return the median of three samples.
 *
 * @param x0 First sample.
 * @param x1 Second sample.
 * @param x2 Third sample.
 * @return Middle value of the three inputs.
 */
int32_t Median3(int32_t x0, int32_t x1, int32_t x2);

/**
 * @brief Update the moving average with a new sample.
 *
 * Maintains an internal ring buffer of @ref MA_LENGTH samples.
 *
 * @param new_sample Latest raw value.
 * @return Averaged result.
 */
int32_t MovingAverage_Update(int32_t new_sample);

#endif /* FILTER_H_ */
