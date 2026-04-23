#ifndef MAX6675_H
#define MAX6675_H

/**
 * @file MAX6675.h
 * @brief Non-blocking driver for the MAX6675 thermocouple ADC.
 *
 * The driver uses interrupt driven SPI transfers and is safe for use in
 * safety related firmware (IEC 62304). All operations are deterministic and
 * require the caller to poll for completion.
 */

#include "stm32h7xx_hal.h"
#include "cmsis_os2.h"
#include <stdbool.h>

/* Set to 1 when the SPI peripheral is configured for 16-bit frames
 * (CubeMX → Data Size = 16-bit).  Leave at 0 if you use 8-bit frames.      */
#define MAX6675_SPI_16BIT   1

/*---------------------------------------------------------------------------
 *  Handle – treat the first four fields as read-only after init
 *---------------------------------------------------------------------------*/
typedef struct
{
    SPI_HandleTypeDef *hspi;          /* SPI bus                                */
    GPIO_TypeDef      *cs_port;       /* CS GPIO port                           */
    uint16_t           cs_pin;        /* CS GPIO pin                            */
    float              calib_offsetC; /* +ve → reads lower, –ve → reads higher  */

    /* --- internal fields (driver uses them) --------------------------------*/
    volatile uint16_t  raw_word;
#if !MAX6675_SPI_16BIT
    uint8_t            rxBuf[2];
#endif
    volatile bool      busy;
    volatile bool      ready;
    volatile bool      open;
    osThreadId_t       waiter;        /* task to be signalled                   */
    float              lastTempC;
} MAX6675_t;

/**
 * @brief Initialises the device descriptor.
 *
 * @param dev            Driver instance to configure.
 * @param hspi           Pointer to the SPI handle.
 * @param cs_port        GPIO port for the chip select line.
 * @param cs_pin         Chip select pin number.
 * @param calib_offsetC  Calibration offset in degrees Celsius.
 */
void  MAX6675_Init(MAX6675_t            *dev,
                   SPI_HandleTypeDef    *hspi,
                   GPIO_TypeDef         *cs_port,
                   uint16_t              cs_pin,
                   float                 calib_offsetC);

/**
 * @brief Start an asynchronous temperature conversion.
 * @retval false if a read is already in progress.
 */
bool  MAX6675_StartRead(MAX6675_t *dev);

/**
 * @brief Retrieve the converted temperature if available.
 * @return true if @p tempC has been written with a new value.
 */
bool  MAX6675_GetTempIfReady(MAX6675_t *dev, float *tempC);

/**
 * @brief Callback to be invoked from HAL_SPI_RxCpltCallback().
 */
void  MAX6675_SPIIRQCallback(SPI_HandleTypeDef *hspi);

#endif /* MAX6675_H */
