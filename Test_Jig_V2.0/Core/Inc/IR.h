#ifndef __IR_H__
#define __IR_H__

/**
 * @file IR.h
 * @brief Interface for the MLX90614 infrared temperature sensor.
 *
 * Functions in this module operate the sensor using the STM32 HAL I2C layer
 * and provide floating point temperatures in degrees Celsius.
 */

#include "stm32h7xx_hal.h"
#include "main.h"

/** I²C address of the MLX90614 sensor. */
#define MLX90614_I2C_ADDR (0x5A << 1)

/** Obtain the ambient temperature in °C. */
float GetAmbientTemperature(I2C_HandleTypeDef *i2c);

/** Obtain the object (IR) temperature in °C. */
float GetIRTemperature(I2C_HandleTypeDef *i2c);

/** Initialise application-level state for the IR sensor. */
void IR_init(I2C_HandleTypeDef *i2c);

/** Quick self-test of all configured sensors. */
void TestTemperatureSensors(void);

/** Program a new emissivity value into the sensor. */
HAL_StatusTypeDef MLX90614_SetEmissivity(I2C_HandleTypeDef *i2c, float emissivity);

/** Configure the sensor's FIR/IIR digital filters. */
HAL_StatusTypeDef MLX90614_SetFilters(I2C_HandleTypeDef *i2c, uint8_t firSetting, uint8_t iirSetting);

/** Basic communication check and RAM read. */
HAL_StatusTypeDef MLX90614_Init(I2C_HandleTypeDef *i2c);

/** Low-level register read returning temperature in °C. */
float MLX90614_ReadTemp(I2C_HandleTypeDef *hi2c, uint8_t reg);


#endif /* __IR_H__ */
