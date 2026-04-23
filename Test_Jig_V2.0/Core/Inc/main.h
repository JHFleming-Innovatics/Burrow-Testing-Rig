/* USER CODE BEGIN Header */
/**
  ******************************************************************************
  * @file           : main.h
  * @brief          : Header for main.c file.
  *                   This file contains the common defines of the application.
  ******************************************************************************
  * @attention
  *
  * Copyright (c) 2025 STMicroelectronics.
  * All rights reserved.
  *
  * This software is licensed under terms that can be found in the LICENSE file
  * in the root directory of this software component.
  * If no LICENSE file comes with this software, it is provided AS-IS.
  *
  ******************************************************************************
  */
/* USER CODE END Header */

/* Define to prevent recursive inclusion -------------------------------------*/
#ifndef __MAIN_H
#define __MAIN_H

#ifdef __cplusplus
extern "C" {
#endif

/* Includes ------------------------------------------------------------------*/
#include "stm32h7xx_hal.h"

/* Private includes ----------------------------------------------------------*/
/* USER CODE BEGIN Includes */

/* USER CODE END Includes */

/* Exported types ------------------------------------------------------------*/
/* USER CODE BEGIN ET */

/* USER CODE END ET */

/* Exported constants --------------------------------------------------------*/
/* USER CODE BEGIN EC */

/* USER CODE END EC */

/* Exported macro ------------------------------------------------------------*/
/* USER CODE BEGIN EM */

/* USER CODE END EM */

/* Exported functions prototypes ---------------------------------------------*/
void Error_Handler(void);

/* USER CODE BEGIN EFP */
unsigned long millis(void);
/* USER CODE END EFP */

/* Private defines -----------------------------------------------------------*/
#define LED1_Pin GPIO_PIN_2
#define LED1_GPIO_Port GPIOE
#define LED2_Pin GPIO_PIN_3
#define LED2_GPIO_Port GPIOE
#define LED3_Pin GPIO_PIN_4
#define LED3_GPIO_Port GPIOE
#define LED4_Pin GPIO_PIN_5
#define LED4_GPIO_Port GPIOE
#define LED5_Pin GPIO_PIN_6
#define LED5_GPIO_Port GPIOE
#define TRIGGER_Pin GPIO_PIN_0
#define TRIGGER_GPIO_Port GPIOC
#define TRIGGER_EXTI_IRQn EXTI0_IRQn
#define DISP_RST_Pin GPIO_PIN_3
#define DISP_RST_GPIO_Port GPIOC
#define ACCEL_ST_Pin GPIO_PIN_2
#define ACCEL_ST_GPIO_Port GPIOA
#define LC1_SCLK_Pin GPIO_PIN_5
#define LC1_SCLK_GPIO_Port GPIOA
#define LC1_DOUT_Pin GPIO_PIN_6
#define LC1_DOUT_GPIO_Port GPIOA
#define LC1_SPEED_Pin GPIO_PIN_4
#define LC1_SPEED_GPIO_Port GPIOC
#define LC1_PDWN_Pin GPIO_PIN_5
#define LC1_PDWN_GPIO_Port GPIOC
#define LC2_PDWN_Pin GPIO_PIN_11
#define LC2_PDWN_GPIO_Port GPIOE
#define LC2_SCLK_Pin GPIO_PIN_12
#define LC2_SCLK_GPIO_Port GPIOE
#define LC2_DOUT_Pin GPIO_PIN_13
#define LC2_DOUT_GPIO_Port GPIOE
#define LC2_SPEED_Pin GPIO_PIN_15
#define LC2_SPEED_GPIO_Port GPIOE
#define LC3_SCLK_Pin GPIO_PIN_13
#define LC3_SCLK_GPIO_Port GPIOB
#define LC3_DOUT_Pin GPIO_PIN_14
#define LC3_DOUT_GPIO_Port GPIOB
#define LC3_SPEED_Pin GPIO_PIN_8
#define LC3_SPEED_GPIO_Port GPIOD
#define LC3_PDWN_Pin GPIO_PIN_9
#define LC3_PDWN_GPIO_Port GPIOD
#define USB_TX_Pin GPIO_PIN_9
#define USB_TX_GPIO_Port GPIOA
#define USB_RX_Pin GPIO_PIN_10
#define USB_RX_GPIO_Port GPIOA
#define IR2_SCL_Pin GPIO_PIN_6
#define IR2_SCL_GPIO_Port GPIOB
#define IR2_SDA_Pin GPIO_PIN_7
#define IR2_SDA_GPIO_Port GPIOB
#define IR2_SCLB8_Pin GPIO_PIN_8
#define IR2_SCLB8_GPIO_Port GPIOB
#define IR1_SDA_Pin GPIO_PIN_9
#define IR1_SDA_GPIO_Port GPIOB

/* USER CODE BEGIN Private defines */

/* USER CODE END Private defines */

#ifdef __cplusplus
}
#endif

#endif /* __MAIN_H */
