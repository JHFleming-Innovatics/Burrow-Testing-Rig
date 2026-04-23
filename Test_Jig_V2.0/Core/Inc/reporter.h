#ifndef REPORTER_H
#define REPORTER_H

/**
 * @file reporter.h
 * @brief JSON telemetry reporter for the UART interface.
 */

#include <stdint.h>
#include <stddef.h>

/**
 * @brief   Snapshot all sensor data, format into JSON, and kick off
 *          a one-shot USART1 interrupt-driven transmit.
 *
 * @note    MX_USART1_UART_Init() must have been called before this, and
 *          in CubeMX the USART1 global interrupt must be enabled.
 *
 * @retval  0 on success (TX started)
 * @retval  1 if formatting failed or buffer overflow
 * @retval  2 if HAL_UART_Transmit_IT() returned error (e.g. busy)
 */
uint8_t Reporter_SendReport(void);

#endif /* REPORTER_H */
