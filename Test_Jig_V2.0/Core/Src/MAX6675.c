#include "max6675.h"

/**
 * @file MAX6675.c
 * @brief Non-blocking SPI driver for the MAX6675.
 */

/* Only one MAX6675 can be “in flight” at a time on a single SPI bus ------- */
static MAX6675_t *g_activeDev = NULL;

static inline void cs_low (const MAX6675_t *d)
{ HAL_GPIO_WritePin(d->cs_port, d->cs_pin, GPIO_PIN_RESET); }

static inline void cs_high(const MAX6675_t *d)
{ HAL_GPIO_WritePin(d->cs_port, d->cs_pin, GPIO_PIN_SET);  }

/*-------------------------------------------------------------------------*/
/**
 * @brief Initialise a MAX6675 descriptor.
 */
void MAX6675_Init(MAX6675_t *dev,
                 SPI_HandleTypeDef *hspi,
                 GPIO_TypeDef *cs_port,
                 uint16_t cs_pin,
                 float calib_offsetC)
{
    dev->hspi           = hspi;
    dev->cs_port        = cs_port;
    dev->cs_pin         = cs_pin;
    dev->calib_offsetC  = calib_offsetC;
    dev->busy           = false;
    dev->ready          = false;
    dev->open           = false;
    dev->lastTempC      = 0.0f;

    /* CS idle-high */
    HAL_GPIO_WritePin(cs_port, cs_pin, GPIO_PIN_SET);
}

/*-------------------------------------------------------------------------*/
/**
 * @brief Start a non-blocking temperature conversion.
 */
bool MAX6675_StartRead(MAX6675_t *dev)
{
    if (dev->busy) return false;          /* previous read still running   */

    dev->busy   = true;
    dev->ready  = false;
    dev->waiter = osThreadGetId();        /* task that launches the read   */
    g_activeDev = dev;                    /* single active device model    */

#if MAX6675_SPI_16BIT
    cs_low(dev);
    if (HAL_SPI_Receive_IT(dev->hspi,
                           (uint8_t *)&dev->raw_word,
                           1) != HAL_OK)
#else
    cs_low(dev);
    if (HAL_SPI_Receive_IT(dev->hspi,
                           dev->rxBuf,
                           2) != HAL_OK)
#endif
    {
        cs_high(dev);
        dev->busy = false;
        return false;
    }
    return true;
}

/*-------------------------------------------------------------------------*/
/*  Call from HAL_SPI_RxCpltCallback()  */
/**
 * @brief ISR callback to finalise an asynchronous read.
 */
void MAX6675_SPIIRQCallback(SPI_HandleTypeDef *hspi)
{
    MAX6675_t *dev = g_activeDev;
    if (!dev || hspi != dev->hspi) return;    /* unrelated SPI activity    */

    cs_high(dev);

    uint16_t word;
#if MAX6675_SPI_16BIT
    word = dev->raw_word;                    /* already correctly ordered */
#else
    word = ((uint16_t)dev->rxBuf[1] << 8) | dev->rxBuf[0];
#endif

    /* D2 = 1 → thermocouple open */
    dev->open = (word & 0x0004U) ? true : false;

    if (!dev->open)
    {
        word >>= 3;                          /* bits D14…D3 → 12-bit temp */
        dev->lastTempC = (word * 0.25f) - dev->calib_offsetC;
    }

    dev->busy  = false;
    dev->ready = true;

    if (dev->waiter)
        osThreadFlagsSet(dev->waiter, 0x01); /* wake the task */
}

/*-------------------------------------------------------------------------*/
/**
 * @brief Return the last temperature if conversion has completed.
 */
bool MAX6675_GetTempIfReady(MAX6675_t *dev, float *tempC)
{
    if (!dev->ready || dev->open) return false;

    *tempC     = dev->lastTempC;
    dev->ready = false;                      /* consume the value */
    return true;
}
