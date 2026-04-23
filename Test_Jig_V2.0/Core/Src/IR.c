/**
 * @file IR.c
 * @brief Driver routines for the MLX90614 infrared sensor.
 *
 * All functions use the HAL API and avoid dynamic allocation. Error codes from
 * the HAL are propagated without modification.
 */
#include "main.h"
#include "IR.h"
#include <string.h>
#include <stdio.h>

extern I2C_HandleTypeDef hi2c1;
extern I2C_HandleTypeDef hi2c4;

extern UART_HandleTypeDef huart1;

char i2cdataIR[2];
char i2cdataAM[2];

uint8_t txdata_i2c1[40] = "Temp Sensor 1 Communication Success\n\r";
uint8_t txdata_i2c2[40] = "Temp Sensor 2 Communication Success\n\r";
uint8_t txdata_i2c3[40] = "External Sensor Communication Success\n\r";



//
//char uart_bufferIR[50];
//char uart_bufferAM[50];
//
//char irTempBuffer[20];
//char AMTempBuffer[20];


/**
 * @brief Minimal initialisation: verify sensor communication.
 */
HAL_StatusTypeDef MLX90614_Init(I2C_HandleTypeDef *i2c) {
    uint8_t testData[2];
    HAL_StatusTypeDef status;

    // Test reading from the ambient temperature register
    status = HAL_I2C_Mem_Read(i2c, MLX90614_I2C_ADDR, 0x06, I2C_MEMADD_SIZE_8BIT, testData, 2, 100);

    return status;
}



/**
 * @brief Poll both configured sensors and emit a UART message.
 */
void TestTemperatureSensors(void)
{
	  if (HAL_I2C_IsDeviceReady(&hi2c1, MLX90614_I2C_ADDR, 1, 100)==HAL_OK)
	  {
		  HAL_UART_Transmit(&huart1, txdata_i2c1, sizeof(txdata_i2c1), 100);
	  }

	  if (HAL_I2C_IsDeviceReady(&hi2c4, MLX90614_I2C_ADDR, 1, 100)==HAL_OK)
	  {
		  HAL_UART_Transmit(&huart1, txdata_i2c2, sizeof(txdata_i2c2), 100);
	  }

}



/**
 * @brief Read the ambient temperature register.
 * @param i2c Pointer to the I2C handle.
 * @return Ambient temperature in degrees Celsius or NaN on error.
 */
float GetAmbientTemperature(I2C_HandleTypeDef *i2c)
{
    /* RAM address 0x06 holds Ta (ambient). */
    float Ta = MLX90614_ReadTemp(i2c, 0x06);
    /* If Ta is NAN, the HAL read failed; caller will see NAN. */
    return Ta;
}

/**
 * @brief Read the object temperature register.
 * @param i2c Pointer to the I2C handle.
 * @return Object temperature in degrees Celsius or NaN on error.
 */
float GetIRTemperature(I2C_HandleTypeDef *i2c)
{
    /* RAM address 0x07 holds Tobj1 (IR). */
    float To = MLX90614_ReadTemp(i2c, 0x07);
    return To;
}

/**
 * @brief Low-level 16-bit read from the sensor and conversion to °C.
 */
float MLX90614_ReadTemp(I2C_HandleTypeDef *i2c, uint8_t reg)
{
    uint8_t buf[2];
    if (HAL_I2C_Mem_Read(i2c, MLX90614_I2C_ADDR, reg,
                         I2C_MEMADD_SIZE_8BIT, buf, 2, 200) != HAL_OK)
    {
        return NAN;  // I²C read failed
    }
    uint16_t raw = ((uint16_t)buf[1] << 8) | buf[0];
    if (raw == 0xFFFFU) {
        return NAN;  // invalid result from sensor
    }
    return ((float)raw * 0.02f) - 273.15f;
}




/**
 * @brief Placeholder for future sensor initialisation.
 */
void IR_init(I2C_HandleTypeDef *i2c)
{

}

/**
 * @brief Write a new emissivity coefficient (0.1–1.0).
 *
 * Performs erase, write and verify of the EEPROM cell.
 */
#include <stdio.h> // For printf

HAL_StatusTypeDef MLX90614_SetEmissivity(I2C_HandleTypeDef *i2c, float emissivity) {
    if (emissivity < 0.1f || emissivity > 1.0f) {
//        printf("Invalid emissivity value: %f\n", emissivity);
        return HAL_ERROR;
    }

    uint16_t emissivityValue = (uint16_t)(65535 * emissivity);
//    printf("Calculated emissivity value: %u\n", emissivityValue);

    uint8_t eraseData[2] = {0x00, 0x00}; // Data to erase the cell

    // Erase the EEPROM cell
    HAL_StatusTypeDef status = HAL_I2C_Mem_Write(i2c, MLX90614_I2C_ADDR, 0x04, I2C_MEMADD_SIZE_8BIT, eraseData, 2, 100);
    HAL_Delay(10); // Wait for erase to complete
    if (status != HAL_OK) {
        printf("EEPROM erase failed.\n");
        return status;
    }

    // Write new emissivity value
//    uint8_t data[2] = {(uint16_t)(emissivityValue >> 8) & 0xFF, (uint16_t)emissivityValue & 0xFF};
    uint8_t data[3] = {0x04,(uint16_t)(emissivityValue >> 0) & 0xFF, (uint16_t)(emissivityValue >> 8) & 0xFF};
    HAL_I2C_Master_Transmit(i2c, MLX90614_I2C_ADDR, (uint8_t*)data, 3, 100);
//    uint8_t data[2] = {emissivityValue & 0xFF, (uint16_t)(emissivityValue >> 8) & 0xFF};
//    status = HAL_I2C_Mem_Write(i2c, MLX90614_I2C_ADDR, 0x04, I2C_MEMADD_SIZE_8BIT, data, 2, 100);
    HAL_Delay(10); // Wait for write to complete
    if (status != HAL_OK) {
        printf("EEPROM write failed.\n");
        return status;
    }

    // Read back to verify
    uint8_t readBack[2];
    status = HAL_I2C_Mem_Read(i2c, MLX90614_I2C_ADDR, 0x04, I2C_MEMADD_SIZE_8BIT, readBack, 2, 100);
    if (status == HAL_OK) {
        uint16_t readValue = (readBack[1] << 8) | readBack[0];
        printf("Read back value: %u\n", readValue);
        if (readValue != emissivityValue) {
            printf("Verification failed. Expected: %u, Got: %u\n", emissivityValue, readValue);
            return HAL_ERROR;
        } else {
            printf("Emissivity successfully written and verified.\n");
        }
    } else {
        printf("Failed to read back EEPROM.\n");
        return status;
    }

    return HAL_OK;
}



/**
 * @brief Configure the sensor's digital FIR and IIR filters.
 */
HAL_StatusTypeDef MLX90614_SetFilters(I2C_HandleTypeDef *i2c, uint8_t firSetting, uint8_t iirSetting) {
    // Valid FIR settings: 128, 256, 512, 1024 (represented as 0x4, 0x5, 0x6, 0x7)
    // Valid IIR settings: (check datasheet for bit settings)
    uint8_t configValue = ((firSetting & 0x7) << 4) | (iirSetting & 0x7);

    uint8_t data[2];
    data[0] = configValue & 0xFF;
    data[1] = 0x00; // High byte (unused in most cases)

    // Write to Config Register1 (EEPROM address 0x05)
    HAL_StatusTypeDef status = HAL_I2C_Mem_Write(i2c, MLX90614_I2C_ADDR, 0x05, I2C_MEMADD_SIZE_8BIT, data, 2, 100);

    // Verify by reading back (optional)
    if (status == HAL_OK) {
        uint8_t readBack[2];
        HAL_I2C_Mem_Read(i2c, MLX90614_I2C_ADDR, 0x05, I2C_MEMADD_SIZE_8BIT, readBack, 2, 100);
        if (readBack[0] != configValue) {
            return HAL_ERROR; // Verification failed
        }
    }

    return status;
}

