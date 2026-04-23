#include "reporter.h"

/**
 * @file reporter.c
 * @brief Formats telemetry into JSON and transmits via UART.
 */
#include "main.h"      /* for extern huart1 and sensor globals */
#include <stdio.h>

extern UART_HandleTypeDef huart1;

#define REPORT_BUF_SIZE   200U

/* Extern sensor globals – adjust names/types as in your project */
extern volatile int32_t   adc1_value, adc2_value, adc3_value;
extern volatile float     motor_Temp;
extern float              ir1_Temperature, ir2_Temperature;
extern float              am1_Temperature, am2_Temperature;
extern float              LC1_gram, LC2_gram, LC3_gram;
extern float              acceleration;

/* Static buffer for JSON report - must be 32-byte aligned for DMA on STM32H7 */
static uint8_t  reportBuf[REPORT_BUF_SIZE] __attribute__((aligned(32)));
static uint32_t reportCount = 0U;    /* MISRA: file-scope, zero-init by linker */

/**
 * @brief Snapshot sensors, format JSON and start DMA transmit.
 *
 * @retval 0 Transmission started successfully
 * @retval 1 Formatting failed or buffer overflow
 * @retval 2 UART busy or other HAL error
 */

uint8_t Reporter_SendReport(void)
{
    /* 1) Snapshot data (atomic on Cortex-M) */
    int32_t adc1 = adc1_value;
    int32_t adc2 = adc2_value;
//    int32_t adc3 = adc3_value;
    float   mt   = motor_Temp;
    float   ir1  = ir1_Temperature;
    float   ir2  = ir2_Temperature;
    float   am1  = am1_Temperature;
    float   am2  = am2_Temperature;
    float   g1   = LC1_gram;
    float   g2   = LC2_gram;
    float   g3   = LC3_gram;
    float   accel   = acceleration;
    uint32_t	time	= HAL_GetTick();



    /* 2) Format JSON safely */
    int len = snprintf((char *)reportBuf, REPORT_BUF_SIZE,
//        "{"
//		  "\"n\":%u,"
//    	  "\"t\":%u,"
//          "\"t_m\":%.2f,"
//          "\"t1\":%.2f,\"t2\":%.2f,\"AM1\":%.2f,\"AM2\":%.2f,"
//          "\"m1\":%.3f,\"m2\":%.3f,\"m3\":%.3f,\"a\":%.2f"
//        "}\r\n",
    		"%u,%u,%.2f,%.2f,%.2f,%.2f,%.2f,%.3f,%.3f,%.2f\r\n",
		/*(unsigned)*/reportCount,
		/*(unsigned)*/time,
        mt,
        ir1, ir2, am1, am2,
        g1, g2, accel
    );

    if ((len <= 0) || ((uint32_t)len >= REPORT_BUF_SIZE))
    {
        return 1;  /* formatting error or overflow */
    }

//    /* 3) Kick off interrupt-driven TX */
//    if (HAL_UART_Transmit_IT(&huart1, reportBuf, (uint16_t)len) != HAL_OK)
//    {
//        return 2;  /* TX busy or error */
//    }

    /* 3) Kick off DMA-driven TX if UART is ready */
    if (huart1.gState != HAL_UART_STATE_READY)
    {
        return 2;  /* previous DMA still busy */
    }

    if (HAL_UART_Transmit_DMA(&huart1, reportBuf, (uint16_t)len) != HAL_OK)
    {
        return 2;  /* error starting DMA */
    }

    reportCount++;

    return 0;  /* success */
}

