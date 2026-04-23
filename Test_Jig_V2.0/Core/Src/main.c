/* USER CODE BEGIN Header */
/**
  ******************************************************************************
  * @file           : main.c
  * @brief          : Main program body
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
/* Includes ------------------------------------------------------------------*/
#include "main.h"
#include "cmsis_os.h"

/* Private includes ----------------------------------------------------------*/
/* USER CODE BEGIN Includes */
#include "filter.h"
#include "visi_genie.h"
#include "MAX6675.h"
#include "stdio.h"
#include "IR.h"
#include "reporter.h"
#include "ui_bridge.h"
#include "temp_share.h"
#include "ui_object_indices.h"
#include "version.h"
/* USER CODE END Includes */

/* Private typedef -----------------------------------------------------------*/
typedef StaticTask_t osStaticThreadDef_t;
typedef StaticQueue_t osStaticMessageQDef_t;
typedef StaticSemaphore_t osStaticSemaphoreDef_t;
/* USER CODE BEGIN PTD */
typedef enum {
	RX_REINITIALIZE,
	RX_READY
} RxStatus;

typedef struct {
    float offset;    /* raw code at zero load */
    float scale;     /* raw codes per unit (grams) */
    float filt;      /* last filtered raw reading */
} LC_Cal;

typedef enum {
    CAL_NONE = 0,
    CAL_CHANNEL_Y,
    CAL_CHANNEL_Z
} CalState_t;

static CalState_t g_calState = CAL_NONE;
/* USER CODE END PTD */

/* Private define ------------------------------------------------------------*/
/* USER CODE BEGIN PD */
#define UART1_BAUD 921600

#define FILTER_ALPHA 0.9f  // smoothing factor: 0<α<1

/* compile-time-constant sample period ≥ datasheet 220 ms ------------------ */
#define PERIOD_MS   250U                     /* ≥ 220 ms per datasheet       */
#define DONE_FLAG   0x01


//Screen
#define RX_BUF_SIZE			64
#define UPDATE_INTERVAL		10

#define CW	0
#define CCW 1



/* ---- Accelerometer calibration ---------------------------------------- */
#define ACCEL_CAL_SAMPLES    1024U      /* how many codes to average       */

/* -------------- ADC / front-end scaling constants -------------------- */
#define ADC_FS_VOLT          3.30f                     /* Vref            */
#define ADC_LSB_VOLT         (ADC_FS_VOLT / 16383.0f)   /* 12-bit result   */
#define INA_GAIN             1.0f                    /* 1 + 49.4k / [open circuit]*/
#define SENSOR_SENS_VpG      0.01318f                  /* 13.18 mV / g    */

#define KNOWN_MASS_G 100

#define ACC_UI_PERIOD_MS   50U          /* 20 Hz is plenty for digits   */

/* USER CODE END PD */

/* Private macro -------------------------------------------------------------*/
/* USER CODE BEGIN PM */

/* USER CODE END PM */

/* Private variables ---------------------------------------------------------*/
ADC_HandleTypeDef hadc1;

I2C_HandleTypeDef hi2c1;
I2C_HandleTypeDef hi2c4;

SPI_HandleTypeDef hspi1;

TIM_HandleTypeDef htim2;

UART_HandleTypeDef huart4;
UART_HandleTypeDef huart1;
UART_HandleTypeDef huart6;
DMA_HandleTypeDef hdma_usart1_tx;

/* Definitions for Display_Task */
osThreadId_t Display_TaskHandle;
uint32_t Display_TaskBuffer[ 256 ];
osStaticThreadDef_t Display_TaskControlBlock;
const osThreadAttr_t Display_Task_attributes = {
  .name = "Display_Task",
  .cb_mem = &Display_TaskControlBlock,
  .cb_size = sizeof(Display_TaskControlBlock),
  .stack_mem = &Display_TaskBuffer[0],
  .stack_size = sizeof(Display_TaskBuffer),
  .priority = (osPriority_t) osPriorityNormal,
};
/* Definitions for LoadCell_Task */
osThreadId_t LoadCell_TaskHandle;
uint32_t LoadCell_TaskBuffer[ 128 ];
osStaticThreadDef_t LoadCell_TaskControlBlock;
const osThreadAttr_t LoadCell_Task_attributes = {
  .name = "LoadCell_Task",
  .cb_mem = &LoadCell_TaskControlBlock,
  .cb_size = sizeof(LoadCell_TaskControlBlock),
  .stack_mem = &LoadCell_TaskBuffer[0],
  .stack_size = sizeof(LoadCell_TaskBuffer),
  .priority = (osPriority_t) osPriorityHigh,
};
/* Definitions for MotorTemp_Task */
osThreadId_t MotorTemp_TaskHandle;
uint32_t MotorTemp_TaskBuffer[ 128 ];
osStaticThreadDef_t MotorTemp_TaskControlBlock;
const osThreadAttr_t MotorTemp_Task_attributes = {
  .name = "MotorTemp_Task",
  .cb_mem = &MotorTemp_TaskControlBlock,
  .cb_size = sizeof(MotorTemp_TaskControlBlock),
  .stack_mem = &MotorTemp_TaskBuffer[0],
  .stack_size = sizeof(MotorTemp_TaskBuffer),
  .priority = (osPriority_t) osPriorityBelowNormal7,
};
/* Definitions for IR_Task */
osThreadId_t IR_TaskHandle;
uint32_t IR_TaskBuffer[ 128 ];
osStaticThreadDef_t IR_TaskControlBlock;
const osThreadAttr_t IR_Task_attributes = {
  .name = "IR_Task",
  .cb_mem = &IR_TaskControlBlock,
  .cb_size = sizeof(IR_TaskControlBlock),
  .stack_mem = &IR_TaskBuffer[0],
  .stack_size = sizeof(IR_TaskBuffer),
  .priority = (osPriority_t) osPriorityBelowNormal7,
};
/* Definitions for Reporter_Task */
osThreadId_t Reporter_TaskHandle;
uint32_t Reporter_TaskBuffer[ 256 ];
osStaticThreadDef_t Reporter_TaskControlBlock;
const osThreadAttr_t Reporter_Task_attributes = {
  .name = "Reporter_Task",
  .cb_mem = &Reporter_TaskControlBlock,
  .cb_size = sizeof(Reporter_TaskControlBlock),
  .stack_mem = &Reporter_TaskBuffer[0],
  .stack_size = sizeof(Reporter_TaskBuffer),
  .priority = (osPriority_t) osPriorityRealtime,
};
/* Definitions for LCPollingTask */
osThreadId_t LCPollingTaskHandle;
uint32_t LCPollingTaskBuffer[ 128 ];
osStaticThreadDef_t LCPollingTaskControlBlock;
const osThreadAttr_t LCPollingTask_attributes = {
  .name = "LCPollingTask",
  .cb_mem = &LCPollingTaskControlBlock,
  .cb_size = sizeof(LCPollingTaskControlBlock),
  .stack_mem = &LCPollingTaskBuffer[0],
  .stack_size = sizeof(LCPollingTaskBuffer),
  .priority = (osPriority_t) osPriorityHigh1,
};
/* Definitions for qUILoadCell */
osMessageQueueId_t qUILoadCellHandle;
uint8_t qUILoadCellBuffer[ 16 * sizeof( UiLoadCellMsg ) ];
osStaticMessageQDef_t qUILoadCellControlBlock;
const osMessageQueueAttr_t qUILoadCell_attributes = {
  .name = "qUILoadCell",
  .cb_mem = &qUILoadCellControlBlock,
  .cb_size = sizeof(qUILoadCellControlBlock),
  .mq_mem = &qUILoadCellBuffer,
  .mq_size = sizeof(qUILoadCellBuffer)
};
/* Definitions for qUiAccel */
osMessageQueueId_t qUiAccelHandle;
uint8_t qUiAccelBuffer[ 32 * sizeof( UiAccelMsg ) ];
osStaticMessageQDef_t qUiAccelControlBlock;
const osMessageQueueAttr_t qUiAccel_attributes = {
  .name = "qUiAccel",
  .cb_mem = &qUiAccelControlBlock,
  .cb_size = sizeof(qUiAccelControlBlock),
  .mq_mem = &qUiAccelBuffer,
  .mq_size = sizeof(qUiAccelBuffer)
};
/* Definitions for qUiTemp */
osMessageQueueId_t qUiTempHandle;
uint8_t qUiTempBuffer[ 8 * sizeof( UiTempMsg ) ];
osStaticMessageQDef_t qUiTempControlBlock;
const osMessageQueueAttr_t qUiTemp_attributes = {
  .name = "qUiTemp",
  .cb_mem = &qUiTempControlBlock,
  .cb_size = sizeof(qUiTempControlBlock),
  .mq_mem = &qUiTempBuffer,
  .mq_size = sizeof(qUiTempBuffer)
};
/* Definitions for reporterSemaphore */
osSemaphoreId_t reporterSemaphoreHandle;
osStaticSemaphoreDef_t reporterSemaphoreControlBlock;
const osSemaphoreAttr_t reporterSemaphore_attributes = {
  .name = "reporterSemaphore",
  .cb_mem = &reporterSemaphoreControlBlock,
  .cb_size = sizeof(reporterSemaphoreControlBlock),
};
/* Definitions for lc1Semaphore */
osSemaphoreId_t lc1SemaphoreHandle;
osStaticSemaphoreDef_t lc1SemaphoreControlBlock;
const osSemaphoreAttr_t lc1Semaphore_attributes = {
  .name = "lc1Semaphore",
  .cb_mem = &lc1SemaphoreControlBlock,
  .cb_size = sizeof(lc1SemaphoreControlBlock),
};
/* Definitions for lc2Semaphore */
osSemaphoreId_t lc2SemaphoreHandle;
osStaticSemaphoreDef_t lc2SemaphoreControlBlock;
const osSemaphoreAttr_t lc2Semaphore_attributes = {
  .name = "lc2Semaphore",
  .cb_mem = &lc2SemaphoreControlBlock,
  .cb_size = sizeof(lc2SemaphoreControlBlock),
};
/* USER CODE BEGIN PV */
/** Firmware version constant defined at build time. */
const char FW_VERSION_STR[] = FW_VERSION_STRING;


struct RxBuffer {
    uint8_t data[RX_BUF_SIZE];
    uint8_t head; // read from head
    uint8_t tail; // write from tail
    uint8_t count;
    uint8_t new;
    RxStatus status;
} rx_buffer;


uint8_t is_reading_lc_1 = 0;
uint8_t is_reading_lc_2 = 0;

uint8_t temp_cal_cold = 0;
uint8_t temp_cal_hot = 0;

/* Hard-coded calibration for each load cell.  Format: { offset, scale, filt }
 *   offset = LC*_raw (UART debug print) with NO load applied
 *   scale  = (offset - LC*_raw_with_load) / KNOWN_MASS_G
 * Replace the values below with readings from your new load cells, then
 * delete the CALIBRATION DEBUG block in StartLCPollingTask.              */
static LC_Cal lc1 = { -24700.0f, 2045.5f, 0.0f };   /* LC1 (Y) – UPDATE ME */
static LC_Cal lc2 = { -26800.0f, 423.2f, 0.0f };   /* LC2 (Z) – UPDATE ME */
static LC_Cal lc3 = { 22300.0f, 428.8f, 0.0f };   /* LC3 (unused for now) */


static uint32_t accelZeroCode = 0U;     /* raw ADC code representing 0 g   */

//Reporting Trigger//
volatile bool g_report_enable = false;   /* 0 = off, 1 = on */
volatile bool g_trigger_ui_update = false;  /* Flag to update UI from task context */



// Global (or static) variables to hold the latest readings
volatile int32_t adc1_value = 0, adc2_value = 0, adc3_value = 0;

// UART transmit buffer
char uartBuf[64];

//---- IR TEMP Vars------------//

float ir1_Temperature = 0;
float ir2_Temperature = 0;
float am1_Temperature = 0;
float am2_Temperature = 0;

uint32_t IRCounter = 0;


//---- Load Cell Vars------------//
float LC1_gram = 0.0f;
float LC2_gram = 0.0f;
float LC3_gram = 0.0f;



//---- Motor TEMP Vars------------//

volatile float motor_Temp = 0.0f;
float motor_Temp_offset = 0;


//---- ADC Vars------------//

UiLoadCellMsg global_m; // Just for debugging

uint16_t ADC_VAL;

float sensitivity = 0.01318;      // Sensitivity in V/g
float V0g = 1.65;
float voltage = 0;
float correctionFactor = 0.8330;
float correctionFactorAccel=1;



uint32_t adc_val;
uint32_t adc_count = 0;

//float acceleration[3] = {0};
float acceleration = 0;
int indx = 0;
float AverageVoltage = 0;
float AverageAcceleration = 0;
float average_adc_val = 0;

#define ADC_BUFFER_SIZE 10
//uint32_t adc_buffer[ADC_BUFFER_SIZE] = {0}; // Buffer to hold ADC values
//uint32_t adc_sum = 0;                   // Sum of values in the buffer
uint32_t buffer_index = 0;
uint32_t accelCount = 0;
uint8_t accelZeroFlag = 0;

static float accelOffset = 0.0f;

uint32_t raw = 0;
float vibration = 0;


volatile uint8_t tx_done = 1;
uint8_t displayInit = 0;

volatile int16_t g_accel_latest_x10 = 0;   /* 0.1 g units */


/* USER CODE END PV */

/* Private function prototypes -----------------------------------------------*/
void SystemClock_Config(void);
static void MPU_Config(void);
static void MX_GPIO_Init(void);
static void MX_DMA_Init(void);
static void MX_USART1_UART_Init(void);
static void MX_USART6_UART_Init(void);
static void MX_ADC1_Init(void);
static void MX_SPI1_Init(void);
static void MX_UART4_Init(void);
static void MX_I2C1_Init(void);
static void MX_I2C4_Init(void);
static void MX_TIM2_Init(void);
void StartDisplay_Task(void *argument);
void StartLoadCell_Task(void *argument);
void StartMotorTemp_Task(void *argument);
void StartIR_TASK(void *argument);
void StartReporter_Task(void *argument);
void StartLCPollingTask(void *argument);

/* USER CODE BEGIN PFP */

#include <stdarg.h>
char buffer[100];

/* USER CODE BEGIN LoadCell_Helpers */
/**
 * @brief Zero the Y-axis load cell.
 *
 * Stores the current filtered reading as the reference offset. No dynamic
 * memory is used in accordance with IEC 62304 Class B design constraints.
 *
 * @param raw_filt Current filtered ADC code.
 */
static void LoadCell_Tare1(float raw_filt)
{
    lc1.offset = raw_filt;
}

/**
 * @brief Calibrate the Y-axis load cell scale factor.
 *
 * @param raw_filt            Filtered ADC code with the calibration mass
 *                            applied.
 * @param physical_weight_grams  Mass of the calibration weight in grams.
 */
static void LoadCell_Calibrate1(float raw_filt, float physical_weight_grams)
{
    if (physical_weight_grams <= 0.0f) {
        return; /* avoid division by zero or negative mass */
    }
    /* raw_filt should be below offset (because load pulls it down),
       so (offset - raw_filt) is positive. Dividing by a positive mass yields positive scale. */
    lc1.scale = (lc1.offset - raw_filt) / physical_weight_grams;
}

/**
 * @brief Zero the Z-axis load cell.
 *
 * @param raw_filt Current filtered ADC code used as the new zero.
 */
static void LoadCell_Tare2(float raw_filt)
{
    lc2.offset = raw_filt;
}

/**
 * @brief Calibrate the Z-axis load cell scale factor.
 *
 * @param raw_filt            Filtered ADC code with a known mass applied.
 * @param physical_weight_grams  The mass of the calibration weight in grams.
 */
static void LoadCell_Calibrate2(float raw_filt, float physical_weight_grams)
{
    if (physical_weight_grams <= 0.0f) {
        return;
    }
    lc2.scale = (lc2.offset - raw_filt) / physical_weight_grams;
}

/* USER CODE BEGIN LoadCell_Helpers */
/**
 * @brief Zero the Y-axis load cell.
 *
 * Stores the current filtered reading as the reference offset. No dynamic
 * memory is used in accordance with IEC 62304 Class B design constraints.
 *
 * @param raw_filt Current filtered ADC code.
 */
static void LoadCell_Tare3(float raw_filt)
{
    lc3.offset = raw_filt;
}
/* USER CODE END LoadCell_Helpers */


/**
 * @brief Manually configure ADS1231 DRDY_DOUT pins as external interrupts
 */
void ADS1231_EXTI_Init(void)
{
    GPIO_InitTypeDef GPIO_InitStruct = {0};

    // Configure as input (already done by CubeMX, but safe to reconfigure mode)
    GPIO_InitStruct.Pin = LC1_DOUT_Pin;
    GPIO_InitStruct.Mode = GPIO_MODE_IT_FALLING;   // Interrupt on falling edge
    GPIO_InitStruct.Pull = GPIO_NOPULL;
    HAL_GPIO_Init(LC1_DOUT_GPIO_Port, &GPIO_InitStruct);

	GPIO_InitStruct.Pin = LC2_DOUT_Pin;
	GPIO_InitStruct.Mode = GPIO_MODE_IT_FALLING;   // Interrupt on falling edge
	GPIO_InitStruct.Pull = GPIO_NOPULL;
	HAL_GPIO_Init(LC2_DOUT_GPIO_Port, &GPIO_InitStruct);

    // Enable NVIC interrupt for this EXTI line
    HAL_NVIC_SetPriority(EXTI9_5_IRQn, 5, 0);
    HAL_NVIC_EnableIRQ(EXTI9_5_IRQn);

    HAL_NVIC_SetPriority(EXTI15_10_IRQn, 5, 0);
	HAL_NVIC_EnableIRQ(EXTI15_10_IRQn);
}

/**
 * @brief Lightweight printf over USART1.
 *
 * Uses a fixed buffer and HAL_UART_Transmit to avoid dynamic allocation as
 * required for IEC 62304 Class B devices.
 *
 * @param fmt Format string as in printf.
 * @param ... Variable arguments for the format string.
 */
void myprintf(const char *fmt, ...) {
  va_list args;
  va_start(args, fmt);
  vsnprintf(buffer, sizeof(buffer), fmt, args);
  va_end(args);

  int len = strlen(buffer);
  HAL_UART_Transmit(&huart1, (uint8_t*)buffer, len, 1000);
}



/**
 * @brief Re-start asynchronous UART reception.
 *
 * Called from the RX complete callback to keep reception running. Any HAL
 * error results in a request to re-initialise the UART at a higher level.
 *
 * @retval RX_READY Reception successfully restarted.
 * @retval RX_REINITIALIZE Hardware error occurred.
 */
RxStatus ReInitializeRX() {
        HAL_StatusTypeDef res = HAL_UART_Receive_IT(&huart4, &rx_buffer.new, 1);
        if (res != HAL_OK) {
                //myprintf("Failed to Initialize RX Interrupt\r\n");
                return RX_REINITIALIZE;
        }
	return RX_READY;
}


/**
 * @brief Initialise UART4 reception buffer.
 *
 * Clears the software FIFO and starts an interrupt-driven receive for the
 * first byte. Designed to be deterministic for IEC 62304 compliance.
 *
 * @retval RX_READY      Initialisation succeeded.
 * @retval RX_REINITIALIZE HAL returned an error.
 */
RxStatus InitializeRX() {
        rx_buffer.count = 0;
        rx_buffer.head = 0;
        rx_buffer.tail = 0;
        rx_buffer.new = 0;
	memset(rx_buffer.data, 0, RX_BUF_SIZE);

	HAL_StatusTypeDef res = HAL_UART_Receive_IT(&huart4, &rx_buffer.new, 1);
	if (res != HAL_OK) {
		return RX_REINITIALIZE;
	}
	return RX_READY;
}


/**
 * @brief Hardware reset of the 4D Systems display.
 */
void ResetDisplay() {
        HAL_GPIO_WritePin(DISP_RST_GPIO_Port, DISP_RST_Pin, GPIO_PIN_RESET);
        HAL_Delay(500);
        HAL_GPIO_WritePin(DISP_RST_GPIO_Port, DISP_RST_Pin, GPIO_PIN_SET);
        HAL_Delay(3000);
}


/**
 * @brief Millisecond tick getter used by the UI tasks.
 */
unsigned long millis(void) {
        return HAL_GetTick();
}



/**
 * @brief Return the number of bytes currently in the UART RX buffer.
 */
uint16_t genieGetByteCount() {
        //myprintf("Genie Bytes Available : %i\r\n",rx_buffer.count);
        return rx_buffer.count;
}


/**
 * @brief Transmit one byte to the LCD module.
 *
 * Non-blocking transmit that waits for the previous byte to finish. This keeps
 * UI updates responsive without using dynamic memory.
 *
 * @param c Byte to send.
 */
void geniePutByte(uint8_t c)
{
    // Wait until the previous transmission completes.
    // This effectively makes it "blocking" again, but uses interrupts under the hood.
    while (!tx_done)
    {
        // Optionally yield or sleep so other threads can run
        // e.g., tx_thread_sleep(1);
    	osDelay(1);
    }

    // Mark TX as busy
    tx_done = 0;

    // Start non-blocking transmit of one byte
    if (HAL_UART_Transmit_IT(&huart4, &c, 1) != HAL_OK)
    {
        // Handle error
        // In case of error, mark tx_done so we don't get stuck
        tx_done = 1;
    }

    // (Optional) Check ReInitializeRX, but typically we do not re‐enable Rx here
    if (rx_buffer.status == RX_REINITIALIZE) {
        rx_buffer.status = ReInitializeRX();
    }
}



/**
 * @brief Retrieve one byte from the RX FIFO.
 *
 * @retval Read byte or 0xFF if buffer empty.
 */
uint8_t genieGetByte() {
        if (rx_buffer.count == 0) return -1;
        uint8_t val = rx_buffer.data[rx_buffer.head++];
        if (rx_buffer.head == RX_BUF_SIZE) rx_buffer.head = 0;
        rx_buffer.count--;
        return val;
}

/**
 * @brief Peek at the next byte without consuming it.
 */
uint8_t geniePeekByte() {
        return rx_buffer.data[rx_buffer.head];

}

// Handlers
/**
 * @brief Simple debug print handler for Genie library.
 */
void myDebugHandler(char *str){
        myprintf("%s\r\n", str);
}

/**
 * @brief Process events from the LCD and act on user input.
 */
void myGenieEventHandler(void) {
	genieFrame Event;
	genieDequeueEvent(&Event);

    if (Event.reportObject.cmd == GENIE_REPORT_EVENT)

    {
        if (Event.reportObject.object == GENIE_OBJ_USERBUTTON)
        {
            uint8_t buttonIndex = Event.reportObject.index;
            uint8_t buttonState = genieGetEventData(&Event);

        }


        if (Event.reportObject.object == GENIE_OBJ_WINBUTTON)
        {
            uint8_t idx   = Event.reportObject.index;
            uint8_t state = genieGetEventData(&Event);

            /* Only act on "button released" */
            if (state == 0U)
            {
                switch(idx)
                {
                    case IDX_BTN_TARE_Y:
                        LoadCell_Tare1(lc1.filt);
                        break;

                    case IDX_BTN_TARE_Z:
                        LoadCell_Tare2(lc2.filt);
                        break;

                    case IDX_BTN_CAL_Y:
                    {
                        const float known_mass_g = KNOWN_MASS_G; // e.g., 100.0f for a 100 g calibration weight
                        LoadCell_Calibrate1(lc1.filt, known_mass_g);
                        break;
                    }

                    case IDX_BTN_CAL_Z:
                    {
                        const float known_mass_g = KNOWN_MASS_G; // e.g., 100.0f for a 100 g calibration weight
                        LoadCell_Calibrate2(lc2.filt, known_mass_g);
                        break;
                    }

                    default:
                        break;
                }
            }

        }

        if ((Event.reportObject.object == GENIE_OBJ_ISWITCH) &&
            (Event.reportObject.index  == IDX_BTN_HOME_ONOFF))
        {
            g_report_enable = (genieGetEventData(&Event) != 0U);
        }


    }

	/********** This can be expanded as more objects are added that need to be captured *************
	*************************************************************************************************
	Event.reportObject.cmd is used to determine the command of that event, such as an reported event
	Event.reportObject.object is used to determine the object type, such as a Slider
	Event.reportObject.index is used to determine the index of the object, such as Slider0
	genieGetEventData(&Event) us used to save the data from the Event, into a variable.
	*************************************************************************************************/
	else if (Event.reportObject.cmd == GENIE_PING) {
	    if (Event.reportObject.object == GENIE_DISCONNECTED) {
	        /* This function runs once, when the LCD is disconnected, because it was turned off or out of sync.
	        You may use this to process necessary code. */


	    } else if (Event.reportObject.object == GENIE_READY) {
	        /* This function runs once, when the LCD is connected and synchronized.
	        You may use this to restore screen widgets, or process other code. */



	        static int recover_times = -1; // how many times did the display recover?
	        recover_times++;
//	        genieWriteStr(0, (String) GENIE_VERSION + "\n\n\tRecovered " + recover_times + " Time(s)!"); // Restore text in Strings0
	    } else if (Event.reportObject.object == GENIE_ACK)

	    {

	    }

	    else if (Event.reportObject.object == GENIE_NAK)

	    {
	        /* If a user issues a genie.Ping(interval) request and it fails,
	        this function will happen every 'interval' times chosen by the user. */
	    }
	}
}


/**
 * @brief HAL callback executed when a byte is received on UART4.
 */
void HAL_UART_RxCpltCallback(UART_HandleTypeDef *huart) {

	rx_buffer.data[rx_buffer.tail++] = rx_buffer.new;
	if (rx_buffer.tail == RX_BUF_SIZE) rx_buffer.tail = 0;

	rx_buffer.count++;

	rx_buffer.status = ReInitializeRX();
}


/**
 * @brief HAL callback executed when UART transmission completes.
 */
void HAL_UART_TxCpltCallback(UART_HandleTypeDef *huart)
{
    // Check which UART just finished transmitting

    if (huart == &huart1)
    {
        /* Optional: signal your task or toggle an LED to show TX done */
    }

    if (huart == &huart4)
    {
        tx_done = 1;  // allow next byte to start
    }
}


/**
 * @brief Read a 24‑bit value from an ADS1231 load‑cell ADC.
 *
 * The function clocks the ADC bit by bit and sign‑extends the result to
 * 32 bits. Timing is deterministic and polling loops include timeouts when
 * integrated into production code.
 *
 * @param sclk_port GPIO port used for the SCLK signal.
 * @param sclk_pin  GPIO pin used for the SCLK signal.
 * @param dout_port GPIO port for the DOUT pin.
 * @param dout_pin  GPIO pin for DOUT.
 * @return Signed 32‑bit conversion result.
 */
static int32_t ADS1231_ReadData(GPIO_TypeDef* sclk_port, uint16_t sclk_pin,
                                GPIO_TypeDef* dout_port, uint16_t dout_pin)
{
    uint32_t result = 0;
//    uint8_t timeout_counter = 0;

    // 1. Wait for DRDY/DOUT to go low
//    while (HAL_GPIO_ReadPin(dout_port, dout_pin) != GPIO_PIN_RESET)
//    {
//    	osDelay(1);
//    }

    for (volatile int j = 0; j < 30; j++) __NOP();

    // 2. Clock out 24 bits, MSB first
    for (int i = 0; i < 24; ++i)
    {
        HAL_GPIO_WritePin(sclk_port, sclk_pin, GPIO_PIN_SET);
        for (volatile int j = 0; j < 30; j++) __NOP();
        HAL_GPIO_WritePin(sclk_port, sclk_pin, GPIO_PIN_RESET);
        for (volatile int j = 0; j < 30; j++) __NOP();

        // sample on falling edge
        GPIO_PinState bit = HAL_GPIO_ReadPin(dout_port, dout_pin);
        result = (result << 1) | (bit == GPIO_PIN_SET ? 1U : 0U);
    }

    // 3. Extra clock to latch DOUT high
    HAL_GPIO_WritePin(sclk_port, sclk_pin, GPIO_PIN_SET);
    HAL_GPIO_WritePin(sclk_port, sclk_pin, GPIO_PIN_RESET);

    // 4. Sign-extend 24→32 bits
    if (result & 0x800000U)
    {
        result |= 0xFF000000U;
    }

    return (int32_t)result;
}


/**
 * @brief  First-order low-pass (exponential) filter update
 * @param  prev    Previous filtered value
 * @param  input   New raw sample
 * @param  alpha   Smoothing factor (0 < alpha < 1)
 *                  – alpha→1: very little smoothing
 *                  – alpha→0: heavy smoothing
 * @retval New filtered value
 */
static inline float LowPassFilter_Update(float prev, float input, float alpha)
{
    return prev + alpha * (input - prev);
}


/**
 * @brief  ADC-1 end-of-conversion ISR
 *         – captures the new sample
 *         – removes the 0 g offset found at boot
 *         – feeds the moving-average ring buffer
 *         – wakes any task waiting on fresh data
 * @param  hadc  pointer to the ADC handle that triggered the interrupt
 */
/* ---- make the buffer signed ------------------------------------------ */
static  int16_t  adc_buffer[ADC_BUFFER_SIZE];
static  int32_t  adc_sum   = 0;

/* ---------------------------------------------------------------------- */
void HAL_ADC_ConvCpltCallback(ADC_HandleTypeDef *hadc)
{
    if (hadc != &hadc1) { return; }              /* not our ADC          */

    /* 1. get 12-bit averaged code -------------------------------------- */
    int16_t raw = (int16_t)HAL_ADC_GetValue(hadc);   /* 0 … 4095          */

    /* 2. remove the zero-g code ---------------------------------------- */
    int16_t corrected = (int16_t)(raw - (int16_t)accelZeroCode);

    /* 3. update circular moving-average buffer ------------------------- */
    adc_sum              = adc_sum - adc_buffer[adc_count] + corrected;
    adc_buffer[adc_count] = corrected;

    if (++adc_count >= ADC_BUFFER_SIZE) { adc_count = 0U; }

    /* 4. engineering units --------------------------------------------- */
    float volts = (float)corrected * ADC_LSB_VOLT;
    acceleration = volts / (INA_GAIN * SENSOR_SENS_VpG);   /* in g */
    ITM_SendChar(acceleration);

    g_accel_latest_x10 = (int16_t)(acceleration * 100.0f);


}



/**
 * @brief SPI RX complete callback used by the MAX6675 driver.
 */
void HAL_SPI_RxCpltCallback(SPI_HandleTypeDef *hspi)
{
    MAX6675_SPIIRQCallback(hspi);            /* pass to driver */
}


/**
 * @brief Determine the accelerometer zero offset.
 *
 * Averages @ref ACCEL_CAL_SAMPLES conversions while the unit is stationary
 * to obtain the 0 g raw code. Must be called after the ADC has started.
 */
static void CalibrateAccelerometer(void)
{
    /* throw away a few conversions so the pipeline is full */
    HAL_Delay(10);

    uint64_t sum = 0ULL;
    for (uint32_t i = 0U; i < ACCEL_CAL_SAMPLES; ++i)
    {
        /* wait for end-of-conversion from the continuous ADC */
        while (__HAL_ADC_GET_FLAG(&hadc1, ADC_FLAG_EOC) == RESET) { }
        sum += HAL_ADC_GetValue(&hadc1);
    }
    accelZeroCode = (uint32_t)(sum / ACCEL_CAL_SAMPLES);   /* remember */

    accelOffset = ((float)accelZeroCode * ADC_LSB_VOLT) - V0g;   /* optional log */

}
/* USER CODE END PFP */

/* Private user code ---------------------------------------------------------*/
/* USER CODE BEGIN 0 */

/* USER CODE END 0 */

/**
  * @brief  The application entry point.
  * @retval int
  */
int main(void)
{

  /* USER CODE BEGIN 1 */

  /* USER CODE END 1 */

  /* MPU Configuration--------------------------------------------------------*/
  MPU_Config();

  /* MCU Configuration--------------------------------------------------------*/

  /* Reset of all peripherals, Initializes the Flash interface and the Systick. */
  HAL_Init();

  /* USER CODE BEGIN Init */

  /* USER CODE END Init */

  /* Configure the system clock */
  SystemClock_Config();

  /* USER CODE BEGIN SysInit */

  /* USER CODE END SysInit */

  /* Initialize all configured peripherals */
  MX_GPIO_Init();
  MX_DMA_Init();
  MX_USART1_UART_Init();
  MX_USART6_UART_Init();
  MX_ADC1_Init();
  MX_SPI1_Init();
  MX_UART4_Init();
  MX_I2C1_Init();
  MX_I2C4_Init();
  MX_TIM2_Init();
  /* USER CODE BEGIN 2 */
  //Start Interrupt for ADC
  HAL_ADC_Start_IT (&hadc1);
  CalibrateAccelerometer();
  // Start reporter interrupt
  HAL_TIM_Base_Start_IT(&htim2);
  /* USER CODE END 2 */

  /* Init scheduler */
  osKernelInitialize();

  /* USER CODE BEGIN RTOS_MUTEX */
  /* add mutexes, ... */
  /* USER CODE END RTOS_MUTEX */

  /* Create the semaphores(s) */
  /* creation of reporterSemaphore */
  reporterSemaphoreHandle = osSemaphoreNew(1, 0, &reporterSemaphore_attributes);

  /* creation of lc1Semaphore */
  lc1SemaphoreHandle = osSemaphoreNew(1, 0, &lc1Semaphore_attributes);

  /* creation of lc2Semaphore */
  lc2SemaphoreHandle = osSemaphoreNew(1, 0, &lc2Semaphore_attributes);

  /* USER CODE BEGIN RTOS_SEMAPHORES */
  /* add semaphores, ... */
  // Configure ADS1231 DRDY pins as external interrupt triggers
  ADS1231_EXTI_Init();
  /* USER CODE END RTOS_SEMAPHORES */

  /* USER CODE BEGIN RTOS_TIMERS */
  /* start timers, add new ones, ... */
  /* USER CODE END RTOS_TIMERS */

  /* Create the queue(s) */
  /* creation of qUILoadCell */
  qUILoadCellHandle = osMessageQueueNew (16, sizeof(UiLoadCellMsg), &qUILoadCell_attributes);

  /* creation of qUiAccel */
  qUiAccelHandle = osMessageQueueNew (32, sizeof(UiAccelMsg), &qUiAccel_attributes);

  /* creation of qUiTemp */
  qUiTempHandle = osMessageQueueNew (8, sizeof(UiTempMsg), &qUiTemp_attributes);

  /* USER CODE BEGIN RTOS_QUEUES */
  /* add queues, ... */
  /* USER CODE END RTOS_QUEUES */

  /* Create the thread(s) */
  /* creation of Display_Task */
  Display_TaskHandle = osThreadNew(StartDisplay_Task, NULL, &Display_Task_attributes);

  /* creation of LoadCell_Task */
  LoadCell_TaskHandle = osThreadNew(StartLoadCell_Task, NULL, &LoadCell_Task_attributes);

  /* creation of MotorTemp_Task */
  MotorTemp_TaskHandle = osThreadNew(StartMotorTemp_Task, NULL, &MotorTemp_Task_attributes);

  /* creation of IR_Task */
  IR_TaskHandle = osThreadNew(StartIR_TASK, NULL, &IR_Task_attributes);

  /* creation of Reporter_Task */
  Reporter_TaskHandle = osThreadNew(StartReporter_Task, NULL, &Reporter_Task_attributes);

  /* creation of LCPollingTask */
  LCPollingTaskHandle = osThreadNew(StartLCPollingTask, NULL, &LCPollingTask_attributes);

  /* USER CODE BEGIN RTOS_THREADS */
  /* add threads, ... */
  /* USER CODE END RTOS_THREADS */

  /* USER CODE BEGIN RTOS_EVENTS */
  /* add events, ... */
  /* USER CODE END RTOS_EVENTS */

  /* Start scheduler */
  osKernelStart();

  /* We should never get here as control is now taken by the scheduler */

  /* Infinite loop */
  /* USER CODE BEGIN WHILE */
  while (1)
  {
    /* USER CODE END WHILE */

    /* USER CODE BEGIN 3 */
  }
  /* USER CODE END 3 */
}

/**
  * @brief System Clock Configuration
  * @retval None
  */
void SystemClock_Config(void)
{
  RCC_OscInitTypeDef RCC_OscInitStruct = {0};
  RCC_ClkInitTypeDef RCC_ClkInitStruct = {0};

  /** Supply configuration update enable
  */
  HAL_PWREx_ConfigSupply(PWR_LDO_SUPPLY);

  /** Configure the main internal regulator output voltage
  */
  __HAL_PWR_VOLTAGESCALING_CONFIG(PWR_REGULATOR_VOLTAGE_SCALE3);

  while(!__HAL_PWR_GET_FLAG(PWR_FLAG_VOSRDY)) {}

  /** Initializes the RCC Oscillators according to the specified parameters
  * in the RCC_OscInitTypeDef structure.
  */
  RCC_OscInitStruct.OscillatorType = RCC_OSCILLATORTYPE_HSE;
  RCC_OscInitStruct.HSEState = RCC_HSE_BYPASS;
  RCC_OscInitStruct.PLL.PLLState = RCC_PLL_ON;
  RCC_OscInitStruct.PLL.PLLSource = RCC_PLLSOURCE_HSE;
  RCC_OscInitStruct.PLL.PLLM = 1;
  RCC_OscInitStruct.PLL.PLLN = 50;
  RCC_OscInitStruct.PLL.PLLP = 2;
  RCC_OscInitStruct.PLL.PLLQ = 4;
  RCC_OscInitStruct.PLL.PLLR = 2;
  RCC_OscInitStruct.PLL.PLLRGE = RCC_PLL1VCIRANGE_3;
  RCC_OscInitStruct.PLL.PLLVCOSEL = RCC_PLL1VCOWIDE;
  RCC_OscInitStruct.PLL.PLLFRACN = 0;
  if (HAL_RCC_OscConfig(&RCC_OscInitStruct) != HAL_OK)
  {
    Error_Handler();
  }

  /** Initializes the CPU, AHB and APB buses clocks
  */
  RCC_ClkInitStruct.ClockType = RCC_CLOCKTYPE_HCLK|RCC_CLOCKTYPE_SYSCLK
                              |RCC_CLOCKTYPE_PCLK1|RCC_CLOCKTYPE_PCLK2
                              |RCC_CLOCKTYPE_D3PCLK1|RCC_CLOCKTYPE_D1PCLK1;
  RCC_ClkInitStruct.SYSCLKSource = RCC_SYSCLKSOURCE_PLLCLK;
  RCC_ClkInitStruct.SYSCLKDivider = RCC_SYSCLK_DIV1;
  RCC_ClkInitStruct.AHBCLKDivider = RCC_HCLK_DIV1;
  RCC_ClkInitStruct.APB3CLKDivider = RCC_APB3_DIV2;
  RCC_ClkInitStruct.APB1CLKDivider = RCC_APB1_DIV4;
  RCC_ClkInitStruct.APB2CLKDivider = RCC_APB2_DIV4;
  RCC_ClkInitStruct.APB4CLKDivider = RCC_APB4_DIV4;

  if (HAL_RCC_ClockConfig(&RCC_ClkInitStruct, FLASH_LATENCY_4) != HAL_OK)
  {
    Error_Handler();
  }
}

/**
  * @brief ADC1 Initialization Function
  * @param None
  * @retval None
  */
static void MX_ADC1_Init(void)
{

  /* USER CODE BEGIN ADC1_Init 0 */

  /* USER CODE END ADC1_Init 0 */

  ADC_MultiModeTypeDef multimode = {0};
  ADC_ChannelConfTypeDef sConfig = {0};

  /* USER CODE BEGIN ADC1_Init 1 */

  /* USER CODE END ADC1_Init 1 */

  /** Common config
  */
  hadc1.Instance = ADC1;
  hadc1.Init.ClockPrescaler = ADC_CLOCK_ASYNC_DIV2;
  hadc1.Init.Resolution = ADC_RESOLUTION_14B;
  hadc1.Init.ScanConvMode = ADC_SCAN_DISABLE;
  hadc1.Init.EOCSelection = ADC_EOC_SINGLE_CONV;
  hadc1.Init.LowPowerAutoWait = DISABLE;
  hadc1.Init.ContinuousConvMode = ENABLE;
  hadc1.Init.NbrOfConversion = 1;
  hadc1.Init.DiscontinuousConvMode = DISABLE;
  hadc1.Init.ExternalTrigConv = ADC_SOFTWARE_START;
  hadc1.Init.ExternalTrigConvEdge = ADC_EXTERNALTRIGCONVEDGE_NONE;
  hadc1.Init.ConversionDataManagement = ADC_CONVERSIONDATA_DR;
  hadc1.Init.Overrun = ADC_OVR_DATA_PRESERVED;
  hadc1.Init.LeftBitShift = ADC_LEFTBITSHIFT_NONE;
  hadc1.Init.OversamplingMode = ENABLE;
  hadc1.Init.Oversampling.Ratio = 32;
  hadc1.Init.Oversampling.RightBitShift = ADC_RIGHTBITSHIFT_4;
  hadc1.Init.Oversampling.TriggeredMode = ADC_TRIGGEREDMODE_SINGLE_TRIGGER;
  hadc1.Init.Oversampling.OversamplingStopReset = ADC_REGOVERSAMPLING_CONTINUED_MODE;
  if (HAL_ADC_Init(&hadc1) != HAL_OK)
  {
    Error_Handler();
  }

  /** Configure the ADC multi-mode
  */
  multimode.Mode = ADC_MODE_INDEPENDENT;
  if (HAL_ADCEx_MultiModeConfigChannel(&hadc1, &multimode) != HAL_OK)
  {
    Error_Handler();
  }

  /** Configure Regular Channel
  */
  sConfig.Channel = ADC_CHANNEL_15;
  sConfig.Rank = ADC_REGULAR_RANK_1;
  sConfig.SamplingTime = ADC_SAMPLETIME_32CYCLES_5;
  sConfig.SingleDiff = ADC_SINGLE_ENDED;
  sConfig.OffsetNumber = ADC_OFFSET_NONE;
  sConfig.Offset = 0;
  sConfig.OffsetSignedSaturation = DISABLE;
  if (HAL_ADC_ConfigChannel(&hadc1, &sConfig) != HAL_OK)
  {
    Error_Handler();
  }
  /* USER CODE BEGIN ADC1_Init 2 */

  /* USER CODE END ADC1_Init 2 */

}

/**
  * @brief I2C1 Initialization Function
  * @param None
  * @retval None
  */
static void MX_I2C1_Init(void)
{

  /* USER CODE BEGIN I2C1_Init 0 */

  /* USER CODE END I2C1_Init 0 */

  /* USER CODE BEGIN I2C1_Init 1 */

  /* USER CODE END I2C1_Init 1 */
  hi2c1.Instance = I2C1;
  hi2c1.Init.Timing = 0x00C0EAFF;
  hi2c1.Init.OwnAddress1 = 0;
  hi2c1.Init.AddressingMode = I2C_ADDRESSINGMODE_7BIT;
  hi2c1.Init.DualAddressMode = I2C_DUALADDRESS_DISABLE;
  hi2c1.Init.OwnAddress2 = 0;
  hi2c1.Init.OwnAddress2Masks = I2C_OA2_NOMASK;
  hi2c1.Init.GeneralCallMode = I2C_GENERALCALL_DISABLE;
  hi2c1.Init.NoStretchMode = I2C_NOSTRETCH_DISABLE;
  if (HAL_I2C_Init(&hi2c1) != HAL_OK)
  {
    Error_Handler();
  }

  /** Configure Analogue filter
  */
  if (HAL_I2CEx_ConfigAnalogFilter(&hi2c1, I2C_ANALOGFILTER_ENABLE) != HAL_OK)
  {
    Error_Handler();
  }

  /** Configure Digital filter
  */
  if (HAL_I2CEx_ConfigDigitalFilter(&hi2c1, 0) != HAL_OK)
  {
    Error_Handler();
  }
  /* USER CODE BEGIN I2C1_Init 2 */

  /* USER CODE END I2C1_Init 2 */

}

/**
  * @brief I2C4 Initialization Function
  * @param None
  * @retval None
  */
static void MX_I2C4_Init(void)
{

  /* USER CODE BEGIN I2C4_Init 0 */

  /* USER CODE END I2C4_Init 0 */

  /* USER CODE BEGIN I2C4_Init 1 */

  /* USER CODE END I2C4_Init 1 */
  hi2c4.Instance = I2C4;
  hi2c4.Init.Timing = 0x00C0EAFF;
  hi2c4.Init.OwnAddress1 = 0;
  hi2c4.Init.AddressingMode = I2C_ADDRESSINGMODE_7BIT;
  hi2c4.Init.DualAddressMode = I2C_DUALADDRESS_DISABLE;
  hi2c4.Init.OwnAddress2 = 0;
  hi2c4.Init.OwnAddress2Masks = I2C_OA2_NOMASK;
  hi2c4.Init.GeneralCallMode = I2C_GENERALCALL_DISABLE;
  hi2c4.Init.NoStretchMode = I2C_NOSTRETCH_DISABLE;
  if (HAL_I2C_Init(&hi2c4) != HAL_OK)
  {
    Error_Handler();
  }

  /** Configure Analogue filter
  */
  if (HAL_I2CEx_ConfigAnalogFilter(&hi2c4, I2C_ANALOGFILTER_ENABLE) != HAL_OK)
  {
    Error_Handler();
  }

  /** Configure Digital filter
  */
  if (HAL_I2CEx_ConfigDigitalFilter(&hi2c4, 0) != HAL_OK)
  {
    Error_Handler();
  }
  /* USER CODE BEGIN I2C4_Init 2 */

  /* USER CODE END I2C4_Init 2 */

}

/**
  * @brief SPI1 Initialization Function
  * @param None
  * @retval None
  */
static void MX_SPI1_Init(void)
{

  /* USER CODE BEGIN SPI1_Init 0 */

  /* USER CODE END SPI1_Init 0 */

  /* USER CODE BEGIN SPI1_Init 1 */

  /* USER CODE END SPI1_Init 1 */
  /* SPI1 parameter configuration*/
  hspi1.Instance = SPI1;
  hspi1.Init.Mode = SPI_MODE_MASTER;
  hspi1.Init.Direction = SPI_DIRECTION_2LINES_RXONLY;
  hspi1.Init.DataSize = SPI_DATASIZE_16BIT;
  hspi1.Init.CLKPolarity = SPI_POLARITY_LOW;
  hspi1.Init.CLKPhase = SPI_PHASE_2EDGE;
  hspi1.Init.NSS = SPI_NSS_SOFT;
  hspi1.Init.BaudRatePrescaler = SPI_BAUDRATEPRESCALER_64;
  hspi1.Init.FirstBit = SPI_FIRSTBIT_MSB;
  hspi1.Init.TIMode = SPI_TIMODE_DISABLE;
  hspi1.Init.CRCCalculation = SPI_CRCCALCULATION_DISABLE;
  hspi1.Init.CRCPolynomial = 0x0;
  hspi1.Init.NSSPMode = SPI_NSS_PULSE_ENABLE;
  hspi1.Init.NSSPolarity = SPI_NSS_POLARITY_LOW;
  hspi1.Init.FifoThreshold = SPI_FIFO_THRESHOLD_01DATA;
  hspi1.Init.TxCRCInitializationPattern = SPI_CRC_INITIALIZATION_ALL_ZERO_PATTERN;
  hspi1.Init.RxCRCInitializationPattern = SPI_CRC_INITIALIZATION_ALL_ZERO_PATTERN;
  hspi1.Init.MasterSSIdleness = SPI_MASTER_SS_IDLENESS_00CYCLE;
  hspi1.Init.MasterInterDataIdleness = SPI_MASTER_INTERDATA_IDLENESS_00CYCLE;
  hspi1.Init.MasterReceiverAutoSusp = SPI_MASTER_RX_AUTOSUSP_DISABLE;
  hspi1.Init.MasterKeepIOState = SPI_MASTER_KEEP_IO_STATE_DISABLE;
  hspi1.Init.IOSwap = SPI_IO_SWAP_DISABLE;
  if (HAL_SPI_Init(&hspi1) != HAL_OK)
  {
    Error_Handler();
  }
  /* USER CODE BEGIN SPI1_Init 2 */

  /* USER CODE END SPI1_Init 2 */

}

/**
  * @brief TIM2 Initialization Function
  * @param None
  * @retval None
  */
static void MX_TIM2_Init(void)
{

  /* USER CODE BEGIN TIM2_Init 0 */

  /* USER CODE END TIM2_Init 0 */

  TIM_ClockConfigTypeDef sClockSourceConfig = {0};
  TIM_MasterConfigTypeDef sMasterConfig = {0};

  /* USER CODE BEGIN TIM2_Init 1 */

  /* USER CODE END TIM2_Init 1 */
  htim2.Instance = TIM2;
  htim2.Init.Prescaler = 99;
  htim2.Init.CounterMode = TIM_COUNTERMODE_UP;
  htim2.Init.Period = 999;
  htim2.Init.ClockDivision = TIM_CLOCKDIVISION_DIV1;
  htim2.Init.AutoReloadPreload = TIM_AUTORELOAD_PRELOAD_DISABLE;
  if (HAL_TIM_Base_Init(&htim2) != HAL_OK)
  {
    Error_Handler();
  }
  sClockSourceConfig.ClockSource = TIM_CLOCKSOURCE_INTERNAL;
  if (HAL_TIM_ConfigClockSource(&htim2, &sClockSourceConfig) != HAL_OK)
  {
    Error_Handler();
  }
  sMasterConfig.MasterOutputTrigger = TIM_TRGO_RESET;
  sMasterConfig.MasterSlaveMode = TIM_MASTERSLAVEMODE_DISABLE;
  if (HAL_TIMEx_MasterConfigSynchronization(&htim2, &sMasterConfig) != HAL_OK)
  {
    Error_Handler();
  }
  /* USER CODE BEGIN TIM2_Init 2 */

  /* USER CODE END TIM2_Init 2 */

}

/**
  * @brief UART4 Initialization Function
  * @param None
  * @retval None
  */
static void MX_UART4_Init(void)
{

  /* USER CODE BEGIN UART4_Init 0 */

  /* USER CODE END UART4_Init 0 */

  /* USER CODE BEGIN UART4_Init 1 */

  /* USER CODE END UART4_Init 1 */
  huart4.Instance = UART4;
  huart4.Init.BaudRate = 115200;
  huart4.Init.WordLength = UART_WORDLENGTH_8B;
  huart4.Init.StopBits = UART_STOPBITS_1;
  huart4.Init.Parity = UART_PARITY_NONE;
  huart4.Init.Mode = UART_MODE_TX_RX;
  huart4.Init.HwFlowCtl = UART_HWCONTROL_NONE;
  huart4.Init.OverSampling = UART_OVERSAMPLING_16;
  huart4.Init.OneBitSampling = UART_ONE_BIT_SAMPLE_DISABLE;
  huart4.Init.ClockPrescaler = UART_PRESCALER_DIV1;
  huart4.AdvancedInit.AdvFeatureInit = UART_ADVFEATURE_NO_INIT;
  if (HAL_UART_Init(&huart4) != HAL_OK)
  {
    Error_Handler();
  }
  if (HAL_UARTEx_SetTxFifoThreshold(&huart4, UART_TXFIFO_THRESHOLD_1_8) != HAL_OK)
  {
    Error_Handler();
  }
  if (HAL_UARTEx_SetRxFifoThreshold(&huart4, UART_RXFIFO_THRESHOLD_1_8) != HAL_OK)
  {
    Error_Handler();
  }
  if (HAL_UARTEx_DisableFifoMode(&huart4) != HAL_OK)
  {
    Error_Handler();
  }
  /* USER CODE BEGIN UART4_Init 2 */

  /* USER CODE END UART4_Init 2 */

}

/**
  * @brief USART1 Initialization Function
  * @param None
  * @retval None
  */
static void MX_USART1_UART_Init(void)
{

  /* USER CODE BEGIN USART1_Init 0 */

  /* USER CODE END USART1_Init 0 */

  /* USER CODE BEGIN USART1_Init 1 */

  /* USER CODE END USART1_Init 1 */
  huart1.Instance = USART1;
  huart1.Init.BaudRate = 921600;
  huart1.Init.WordLength = UART_WORDLENGTH_8B;
  huart1.Init.StopBits = UART_STOPBITS_1;
  huart1.Init.Parity = UART_PARITY_NONE;
  huart1.Init.Mode = UART_MODE_TX_RX;
  huart1.Init.HwFlowCtl = UART_HWCONTROL_NONE;
  huart1.Init.OverSampling = UART_OVERSAMPLING_16;
  huart1.Init.OneBitSampling = UART_ONE_BIT_SAMPLE_DISABLE;
  huart1.Init.ClockPrescaler = UART_PRESCALER_DIV1;
  huart1.AdvancedInit.AdvFeatureInit = UART_ADVFEATURE_NO_INIT;
  if (HAL_UART_Init(&huart1) != HAL_OK)
  {
    Error_Handler();
  }
  if (HAL_UARTEx_SetTxFifoThreshold(&huart1, UART_TXFIFO_THRESHOLD_1_8) != HAL_OK)
  {
    Error_Handler();
  }
  if (HAL_UARTEx_SetRxFifoThreshold(&huart1, UART_RXFIFO_THRESHOLD_1_8) != HAL_OK)
  {
    Error_Handler();
  }
  if (HAL_UARTEx_DisableFifoMode(&huart1) != HAL_OK)
  {
    Error_Handler();
  }
  /* USER CODE BEGIN USART1_Init 2 */

  /* USER CODE END USART1_Init 2 */

}

/**
  * @brief USART6 Initialization Function
  * @param None
  * @retval None
  */
static void MX_USART6_UART_Init(void)
{

  /* USER CODE BEGIN USART6_Init 0 */

  /* USER CODE END USART6_Init 0 */

  /* USER CODE BEGIN USART6_Init 1 */

  /* USER CODE END USART6_Init 1 */
  huart6.Instance = USART6;
  huart6.Init.BaudRate = 115200;
  huart6.Init.WordLength = UART_WORDLENGTH_8B;
  huart6.Init.StopBits = UART_STOPBITS_1;
  huart6.Init.Parity = UART_PARITY_NONE;
  huart6.Init.Mode = UART_MODE_TX_RX;
  huart6.Init.HwFlowCtl = UART_HWCONTROL_NONE;
  huart6.Init.OverSampling = UART_OVERSAMPLING_16;
  huart6.Init.OneBitSampling = UART_ONE_BIT_SAMPLE_DISABLE;
  huart6.Init.ClockPrescaler = UART_PRESCALER_DIV1;
  huart6.AdvancedInit.AdvFeatureInit = UART_ADVFEATURE_NO_INIT;
  if (HAL_UART_Init(&huart6) != HAL_OK)
  {
    Error_Handler();
  }
  if (HAL_UARTEx_SetTxFifoThreshold(&huart6, UART_TXFIFO_THRESHOLD_1_8) != HAL_OK)
  {
    Error_Handler();
  }
  if (HAL_UARTEx_SetRxFifoThreshold(&huart6, UART_RXFIFO_THRESHOLD_1_8) != HAL_OK)
  {
    Error_Handler();
  }
  if (HAL_UARTEx_DisableFifoMode(&huart6) != HAL_OK)
  {
    Error_Handler();
  }
  /* USER CODE BEGIN USART6_Init 2 */

  /* USER CODE END USART6_Init 2 */

}

/**
  * Enable DMA controller clock
  */
static void MX_DMA_Init(void)
{

  /* DMA controller clock enable */
  __HAL_RCC_DMA1_CLK_ENABLE();

  /* DMA interrupt init */
  /* DMA1_Stream0_IRQn interrupt configuration */
  HAL_NVIC_SetPriority(DMA1_Stream0_IRQn, 5, 0);
  HAL_NVIC_EnableIRQ(DMA1_Stream0_IRQn);

}

/**
  * @brief GPIO Initialization Function
  * @param None
  * @retval None
  */
static void MX_GPIO_Init(void)
{
  GPIO_InitTypeDef GPIO_InitStruct = {0};
  /* USER CODE BEGIN MX_GPIO_Init_1 */

  /* USER CODE END MX_GPIO_Init_1 */

  /* GPIO Ports Clock Enable */
  __HAL_RCC_GPIOE_CLK_ENABLE();
  __HAL_RCC_GPIOH_CLK_ENABLE();
  __HAL_RCC_GPIOC_CLK_ENABLE();
  __HAL_RCC_GPIOA_CLK_ENABLE();
  __HAL_RCC_GPIOB_CLK_ENABLE();
  __HAL_RCC_GPIOD_CLK_ENABLE();

  /*Configure GPIO pin Output Level */
  HAL_GPIO_WritePin(GPIOE, LED1_Pin|LED2_Pin|LED3_Pin|LED4_Pin
                          |LED5_Pin|LC2_PDWN_Pin|LC2_SCLK_Pin|LC2_SPEED_Pin, GPIO_PIN_RESET);

  /*Configure GPIO pin Output Level */
  HAL_GPIO_WritePin(DISP_RST_GPIO_Port, DISP_RST_Pin, GPIO_PIN_SET);

  /*Configure GPIO pin Output Level */
  HAL_GPIO_WritePin(GPIOA, ACCEL_ST_Pin|LC1_SCLK_Pin, GPIO_PIN_RESET);

  /*Configure GPIO pin Output Level */
  HAL_GPIO_WritePin(GPIOC, LC1_SPEED_Pin|LC1_PDWN_Pin, GPIO_PIN_RESET);

  /*Configure GPIO pin Output Level */
  HAL_GPIO_WritePin(LC3_SCLK_GPIO_Port, LC3_SCLK_Pin, GPIO_PIN_RESET);

  /*Configure GPIO pin Output Level */
  HAL_GPIO_WritePin(GPIOD, LC3_SPEED_Pin|LC3_PDWN_Pin|GPIO_PIN_7, GPIO_PIN_RESET);

  /*Configure GPIO pins : LED1_Pin LED2_Pin LED3_Pin LED4_Pin
                           LED5_Pin LC2_PDWN_Pin LC2_SCLK_Pin LC2_SPEED_Pin */
  GPIO_InitStruct.Pin = LED1_Pin|LED2_Pin|LED3_Pin|LED4_Pin
                          |LED5_Pin|LC2_PDWN_Pin|LC2_SCLK_Pin|LC2_SPEED_Pin;
  GPIO_InitStruct.Mode = GPIO_MODE_OUTPUT_PP;
  GPIO_InitStruct.Pull = GPIO_NOPULL;
  GPIO_InitStruct.Speed = GPIO_SPEED_FREQ_LOW;
  HAL_GPIO_Init(GPIOE, &GPIO_InitStruct);

  /*Configure GPIO pin : TRIGGER_Pin */
  GPIO_InitStruct.Pin = TRIGGER_Pin;
  GPIO_InitStruct.Mode = GPIO_MODE_IT_RISING_FALLING;
  GPIO_InitStruct.Pull = GPIO_NOPULL;
  HAL_GPIO_Init(TRIGGER_GPIO_Port, &GPIO_InitStruct);

  /*Configure GPIO pins : DISP_RST_Pin LC1_SPEED_Pin LC1_PDWN_Pin */
  GPIO_InitStruct.Pin = DISP_RST_Pin|LC1_SPEED_Pin|LC1_PDWN_Pin;
  GPIO_InitStruct.Mode = GPIO_MODE_OUTPUT_PP;
  GPIO_InitStruct.Pull = GPIO_NOPULL;
  GPIO_InitStruct.Speed = GPIO_SPEED_FREQ_LOW;
  HAL_GPIO_Init(GPIOC, &GPIO_InitStruct);

  /*Configure GPIO pin : ACCEL_ST_Pin */
  GPIO_InitStruct.Pin = ACCEL_ST_Pin;
  GPIO_InitStruct.Mode = GPIO_MODE_OUTPUT_PP;
  GPIO_InitStruct.Pull = GPIO_PULLDOWN;
  GPIO_InitStruct.Speed = GPIO_SPEED_FREQ_LOW;
  HAL_GPIO_Init(ACCEL_ST_GPIO_Port, &GPIO_InitStruct);

  /*Configure GPIO pin : LC1_SCLK_Pin */
  GPIO_InitStruct.Pin = LC1_SCLK_Pin;
  GPIO_InitStruct.Mode = GPIO_MODE_OUTPUT_PP;
  GPIO_InitStruct.Pull = GPIO_NOPULL;
  GPIO_InitStruct.Speed = GPIO_SPEED_FREQ_LOW;
  HAL_GPIO_Init(LC1_SCLK_GPIO_Port, &GPIO_InitStruct);

  /*Configure GPIO pin : LC1_DOUT_Pin */
  GPIO_InitStruct.Pin = LC1_DOUT_Pin;
  GPIO_InitStruct.Mode = GPIO_MODE_INPUT;
  GPIO_InitStruct.Pull = GPIO_NOPULL;
  HAL_GPIO_Init(LC1_DOUT_GPIO_Port, &GPIO_InitStruct);

  /*Configure GPIO pin : LC2_DOUT_Pin */
  GPIO_InitStruct.Pin = LC2_DOUT_Pin;
  GPIO_InitStruct.Mode = GPIO_MODE_INPUT;
  GPIO_InitStruct.Pull = GPIO_NOPULL;
  HAL_GPIO_Init(LC2_DOUT_GPIO_Port, &GPIO_InitStruct);

  /*Configure GPIO pin : LC3_SCLK_Pin */
  GPIO_InitStruct.Pin = LC3_SCLK_Pin;
  GPIO_InitStruct.Mode = GPIO_MODE_OUTPUT_PP;
  GPIO_InitStruct.Pull = GPIO_NOPULL;
  GPIO_InitStruct.Speed = GPIO_SPEED_FREQ_LOW;
  HAL_GPIO_Init(LC3_SCLK_GPIO_Port, &GPIO_InitStruct);

  /*Configure GPIO pin : LC3_DOUT_Pin */
  GPIO_InitStruct.Pin = LC3_DOUT_Pin;
  GPIO_InitStruct.Mode = GPIO_MODE_INPUT;
  GPIO_InitStruct.Pull = GPIO_NOPULL;
  HAL_GPIO_Init(LC3_DOUT_GPIO_Port, &GPIO_InitStruct);

  /*Configure GPIO pins : LC3_SPEED_Pin LC3_PDWN_Pin PD7 */
  GPIO_InitStruct.Pin = LC3_SPEED_Pin|LC3_PDWN_Pin|GPIO_PIN_7;
  GPIO_InitStruct.Mode = GPIO_MODE_OUTPUT_PP;
  GPIO_InitStruct.Pull = GPIO_NOPULL;
  GPIO_InitStruct.Speed = GPIO_SPEED_FREQ_LOW;
  HAL_GPIO_Init(GPIOD, &GPIO_InitStruct);

  /*AnalogSwitch Config */
  HAL_SYSCFG_AnalogSwitchConfig(SYSCFG_SWITCH_PC3, SYSCFG_SWITCH_PC3_CLOSE);

  /* EXTI interrupt init*/
  HAL_NVIC_SetPriority(TRIGGER_EXTI_IRQn, 5, 0);
  HAL_NVIC_EnableIRQ(TRIGGER_EXTI_IRQn);

  /* USER CODE BEGIN MX_GPIO_Init_2 */

  /* USER CODE END MX_GPIO_Init_2 */
}

/* USER CODE BEGIN 4 */

/**
 * @brief Handle trigger input changes.
 *
 * Mirrors the external trigger state to the user interface and enables or
 * disables telemetry reporting.
 */
void HAL_GPIO_EXTI_Callback(uint16_t pin)
{
    if (pin == TRIGGER_Pin)
    {
        bool on = (HAL_GPIO_ReadPin(TRIGGER_GPIO_Port, TRIGGER_Pin) == GPIO_PIN_SET);
        g_report_enable = on;

        /* Set flag to update UI from task context - don't call genieWriteObject from interrupt! */
        g_trigger_ui_update = true;
    }/* else if(pin == LC1_DOUT_Pin)  // PA6
    {
    	osSemaphoreRelease(lc1SemaphoreHandle);
    }
    else if(pin == LC2_DOUT_Pin) // PE13
    {
    	osSemaphoreRelease(lc2SemaphoreHandle);
    }*/
}

/* USER CODE END 4 */

/* USER CODE BEGIN Header_StartDisplay_Task */
/**
  * @brief  Function implementing the Display_Task thread.
  * @param  argument: Not used
  * @retval None
  */
/* USER CODE END Header_StartDisplay_Task */
void StartDisplay_Task(void *argument)
{
  /* USER CODE BEGIN 5 */

  HAL_UART_Receive_IT(&huart4, &rx_buffer.new, 1);
  ResetDisplay();
  InitializeRX();
  genieBegin();
  genieAttachEventHandler(myGenieEventHandler);
  unsigned long lastUpdate = 0;
  lastUpdate = millis() - UPDATE_INTERVAL;
  genieActivateForm(0);
  displayInit = 1;

  /* Infinite loop */
  for(;;)
  {
	  /* Copy atomically: 16-bit on Cortex-M is already atomic when aligned */
	  static int16_t prev = 0;
	  int16_t latest = g_accel_latest_x10;

	  if (latest != prev)                 /* changed since last tick       */
	  {
		  prev = latest;
		  UiAccelMsg m = { .g_x10 = latest };
		  (void)osMessageQueuePut(qUiAccelHandle, &m, 0U, 0U);  /* never blocks */
	  }

	  genieDoEvents();

	  /* Handle trigger UI update from interrupt flag */
	  if (g_trigger_ui_update)
	  {
		  g_trigger_ui_update = false;  /* Clear flag */
		  /* Mirror trigger state to Home-screen WinButton */
		  (void)genieWriteObject(GENIE_OBJ_ISWITCH,
		                         IDX_BTN_HOME_ONOFF,
		                         (uint16_t)g_report_enable);
	  }

	  /* USER CODE BEGIN DISP_QUEUE_GET ---------------------------------------- */
	  UiLoadCellMsg m;
	  if (osMessageQueueGet(qUILoadCellHandle, &m, NULL, 0U) == osOK)
	  {
		  UI_LoadCell_Write(&m);             /* sends four genieWriteStr() calls */
	  }

	  /* ---- accelerometer -------------------------------------------------- */
	  UiAccelMsg a;
	  bool have_acc = false;                     /* <-- NEW */

	  while (osMessageQueueGet(qUiAccelHandle, &a, NULL, 0U) == osOK)
	  {
		  have_acc = true;                       /* keep the newest in a      */
	  }                                          /* loop drains the queue     */

	  if (have_acc)                              /* only one write this tick  */
	  {
		  UI_Accel_Write(&a);
	  }

	  /* USER CODE END DISP_QUEUE_GET ------------------------------------------ */

	  /* ---- temperature ---------------------------------------------------- */
	  UiTempMsg t;
	  bool have_t = false;

	  while (osMessageQueueGet(qUiTempHandle, &t, NULL, 0U) == osOK)
	  {
		  have_t = true;                 /* keep newest only */
	  }
	  if (have_t)
	  {
		  UI_Temp_Write(t.motor, t.ir1, t.ir2, t.amb1, t.amb2);
	  }
  //	  UI_Temp_Write(motor_Temp,
  //	                ir1_Temperature, ir2_Temperature,
  //	                am1_Temperature, am2_Temperature);

	  osDelay(10);

	  HAL_GPIO_TogglePin(LED1_GPIO_Port, LED1_Pin);	//Toggle LED1 to show task running
  }
  /* USER CODE END 5 */
}

float filt1, filt2, filt3;

/* USER CODE BEGIN Header_StartLoadCell_Task */
/**
* @brief Function implementing the LoadCell_Task thread.
* @param argument: Not used
* @retval None
*/
/* USER CODE END Header_StartLoadCell_Task */
void StartLoadCell_Task(void *argument)
{
  /* USER CODE BEGIN StartLoadCell_Task */
  HAL_GPIO_WritePin(LC1_SPEED_GPIO_Port, LC1_SPEED_Pin, GPIO_PIN_SET);
  HAL_GPIO_WritePin(LC2_SPEED_GPIO_Port, LC2_SPEED_Pin, GPIO_PIN_SET);
  HAL_GPIO_WritePin(LC3_SPEED_GPIO_Port, LC3_SPEED_Pin, GPIO_PIN_SET);
  HAL_GPIO_WritePin(LC1_PDWN_GPIO_Port, LC1_PDWN_Pin, GPIO_PIN_SET);
  HAL_GPIO_WritePin(LC2_PDWN_GPIO_Port, LC2_PDWN_Pin, GPIO_PIN_SET);
  HAL_GPIO_WritePin(LC3_PDWN_GPIO_Port, LC3_PDWN_Pin, GPIO_PIN_SET);  /* SET = powered on, matches LC1/LC2 */

  /* filter state and raw variables */
  int32_t raw1 = 0, raw2 = 0, raw3 = 0;

  /* seed filter with first readings */
//  raw1  = ADS1231_ReadData(LC1_SCLK_GPIO_Port, LC1_SCLK_Pin,
//								 LC1_DOUT_GPIO_Port, LC1_DOUT_Pin);
//  raw2  = ADS1231_ReadData(LC2_SCLK_GPIO_Port, LC2_SCLK_Pin,
//								 LC2_DOUT_GPIO_Port, LC2_DOUT_Pin);
//  raw3  = ADS1231_ReadData(LC3_SCLK_GPIO_Port, LC3_SCLK_Pin,
//								 LC3_DOUT_GPIO_Port, LC3_DOUT_Pin);

  filt1 = (float)raw1;
  filt2 = (float)raw2;
  filt3 = (float)raw3;

  osDelay(150);

  /* Infinite loop */
  for(;;)
  {
	  /* channel 1 */
//	  if (HAL_GPIO_ReadPin(LC1_DOUT_GPIO_Port, LC1_DOUT_Pin) == GPIO_PIN_RESET)
	  if (osSemaphoreAcquire(lc1SemaphoreHandle, 1) == osOK)
	  {
//		  HAL_NVIC_DisableIRQ(EXTI9_5_IRQn);
		  is_reading_lc_1 = 1;

		  raw1  = -ADS1231_ReadData(LC1_SCLK_GPIO_Port, LC1_SCLK_Pin,
								  LC1_DOUT_GPIO_Port, LC1_DOUT_Pin);
		  filt1 = LowPassFilter_Update(filt1, (float)raw1, FILTER_ALPHA);
		  lc1.filt = filt1;  /* save current filtered raw for Tare/Calibrate */

		  LC1_gram = (filt1 - lc1.offset) / lc1.scale;
//		  HAL_NVIC_EnableIRQ(EXTI9_5_IRQn);
		  is_reading_lc_1 = 0;
	  }

	  /* channel 2 */
	  if (osSemaphoreAcquire(lc2SemaphoreHandle, 1) == osOK)
	  {
//		  HAL_NVIC_DisableIRQ(EXTI15_10_IRQn);
		  is_reading_lc_2 = 1;

		  raw2  = -ADS1231_ReadData(LC2_SCLK_GPIO_Port, LC2_SCLK_Pin,
								  LC2_DOUT_GPIO_Port, LC2_DOUT_Pin);

		  filt2 = LowPassFilter_Update(filt2, (float)raw2, FILTER_ALPHA);
		  lc2.filt = filt2;  /* save current filtered raw for Tare/Calibrate */

		  LC2_gram = (filt2 - lc2.offset) / lc2.scale;

//		  HAL_NVIC_EnableIRQ(EXTI15_10_IRQn);
		  is_reading_lc_2 = 0;

		  /* low-pass in physical units – keeps coefficients intuitive ---------- */
//	              lc2.filt = LowPassFilter_Update(lc2.filt, LC2_gram, FILTER_ALPHA);
	  }

	  /* channel 3 – debug/control channel, polled (no EXTI semaphore) */
	  if (HAL_GPIO_ReadPin(LC3_DOUT_GPIO_Port, LC3_DOUT_Pin) == GPIO_PIN_RESET)
	  {
		  raw3  = -ADS1231_ReadData(LC3_SCLK_GPIO_Port, LC3_SCLK_Pin,
								    LC3_DOUT_GPIO_Port, LC3_DOUT_Pin);
		  filt3 = LowPassFilter_Update(filt3, (float)raw3, FILTER_ALPHA);
		  lc3.filt = filt3;

		  LC3_gram = (filt3 - lc3.offset) / lc3.scale;  /* watch in live expressions */
	  }

	  /* store filtered results */
	  adc1_value = (int32_t)filt1;
	  adc2_value = (int32_t)filt2;
	  adc3_value = (int32_t)filt3;

//	          /* (a) knock out a single bad spike                 */
//	          static int32_t r1_p1 = 0, r1_p2 = 0;           /* previous two samples */
//	          int32_t clean = Median3(raw2, r1_p1, r1_p2);
//	          r1_p2 = r1_p1; r1_p1 = raw2;
//
//	          /* (b) 16-sample moving average                     */
//	          adc1_value = MovingAverage_Update(clean);


	  HAL_GPIO_TogglePin(LED2_GPIO_Port, LED2_Pin);	//Toggle LED2 to show task running
	  UiLoadCellMsg m;
	  m.y_g = LC1_gram;      /* LC-Y = channel 1 */
	  m.z_g = LC2_gram;      /* LC-Z = channel 2                  */

	  global_m = m;

	  /* zero-timeout => if queue is full the oldest sample is discarded    */
	  (void)osMessageQueuePut(qUILoadCellHandle, &m, 0U, 0U);

	  osDelay(1);
  }
  /* USER CODE END StartLoadCell_Task */
}

/* USER CODE BEGIN Header_StartMotorTemp_Task */
/**
* @brief Function implementing the MotorTemp_Task thread.
* @param argument: Not used
* @retval None
*/
/* USER CODE END Header_StartMotorTemp_Task */
void StartMotorTemp_Task(void *argument)
{
  /* USER CODE BEGIN StartMotorTemp_Task */
	// Calibration data: R1 = 20.2, M1 = 26.2, R2 = 24, M2 = 32.2
  static MAX6675_t motorTc;

  MAX6675_Init(&motorTc,
			 &hspi1,                     /* SPI used                     */
			 GPIOD, GPIO_PIN_7,          /* CS on PD7 (your “D7”)        */
			 0.0f);                      /* calibration offset           */
  const float alpha = 0.2f;              /* IIR filter                   */
  float filt = 0.0f;
  float motor_t_scaling = 1.01;
  float motor_t_offset = -3.1;

  /* Infinite loop */
  for(;;)
  {
	  /* 1) Wait for the sensor’s conversion to complete ---------------- */
	  osDelay(PERIOD_MS);

	  /* 2) Launch an interrupt-driven read (returns immediately) ------- */
	  while (!MAX6675_StartRead(&motorTc))
		  osDelay(1);                      /* should not loop, but safe    */

	  /* 3) Sleep until the ISR flags completion ------------------------ */
	  osThreadFlagsWait(DONE_FLAG, osFlagsWaitAny, osWaitForever);

	  /* 4) Pull the temperature; filter and publish -------------------- */
	  float t;
	  if (MAX6675_GetTempIfReady(&motorTc, &t))
	  {
		  filt       += alpha * (t - filt);
		  motor_Temp  = motor_t_scaling * filt + motor_t_offset;
	  }
	  /* If the thermocouple is open the read is ignored */

	  /* USER CODE BEGIN MotorTempPublish */
	  g_temp_latest.motor  = motor_Temp;  /* Use calibrated value, not raw filt */
	  g_temp_latest.bitmap |= BIT_MOTOR;
    TempShare_CheckAndPost();                 /* queue message if all 5 ready */

    /* Also post an immediate UI temperature message so the display
      * receives motor temperature updates even when IR/ambient sensors
      * are not yet available. Uses zero-timeout so it won't block.
      */
    {
      UiTempMsg um = {
        .motor = motor_Temp,
        .ir1   = ir1_Temperature,
        .ir2   = ir2_Temperature,
        .amb1  = am1_Temperature,
        .amb2  = am2_Temperature
      };
      (void)osMessageQueuePut(qUiTempHandle, &um, 0U, 0U);
    }
	  /* USER CODE END MotorTempPublish */

	  if (temp_cal_cold == 1)
	  {
		  temp_cal_cold = 0;
	  }

	  if (temp_cal_hot == 1)
	  {
		  // Store
		  temp_cal_hot = 0;
	  }


//		  uint8_t temp_cal_cold = 0;
//		  uint8_t temp_cal_hot = 0;

	  HAL_GPIO_TogglePin(LED4_GPIO_Port, LED4_Pin);	//Toggle LED4 to show task running
  }
  /* USER CODE END StartMotorTemp_Task */
}

/* USER CODE BEGIN Header_StartIR_TASK */
/**
* @brief Function implementing the IR_Task thread.
* @param argument: Not used
* @retval None
*/
/* USER CODE END Header_StartIR_TASK */
void StartIR_TASK(void *argument)
{
  /* USER CODE BEGIN StartIR_TASK */
	static uint8_t  ir1ErrCount = 0;   // counts consecutive device-ready failures
	static float    prev_ir1     = 0.0f;
	static float    prev_am1     = 0.0f;

	static uint8_t  ir2ErrCount = 0;   // counts consecutive device-ready failures
	static float    prev_ir2     = 0.0f;
	static float    prev_am2     = 0.0f;
	/* Infinite loop */
	for(;;)
	{
//		/* ------------------- IR1 (unchanged) --------------------------- */
//		if (HAL_I2C_IsDeviceReady(&hi2c1, MLX90614_I2C_ADDR, 1,  50) == HAL_OK)
//		{
//			float tmp_ir1 = MLX90614_ReadTemp(&hi2c1, 0x07);
//			float tmp_am1 = MLX90614_ReadTemp(&hi2c1, 0x06);
//
//			if (!isnanf(tmp_ir1)) {
//				prev_ir1 = ir1_Temperature = tmp_ir1;
//			} else {
//				ir1_Temperature = prev_ir1;
//			}
//
//			if (!isnanf(tmp_am1)) {
//				prev_am1 = am1_Temperature = tmp_am1;
//			} else {
//				am1_Temperature = prev_am1;
//			}
//		}
//		else
//		{
//			/* IR1 bus failed; keep last valid */
//			ir1_Temperature = prev_ir1;
//			am1_Temperature = prev_am1;
//		}
//
//		/* ------------------- IR2 (modified) --------------------------- */
//		if (HAL_I2C_IsDeviceReady(&hi2c4, MLX90614_I2C_ADDR, 1,  50) == HAL_OK)
//		{
//			/* 1) Bus OK: perform two reads (Object and Ambient) */
//			float tmp_ir2 = MLX90614_ReadTemp(&hi2c4, 0x07);
//			float tmp_am2 = MLX90614_ReadTemp(&hi2c4, 0x06);
//
//			/* 2) If each read returned a real number, update prev*. Otherwise, keep prev*. */
//			if (!isnanf(tmp_ir2))
//			{
//				prev_ir2 = ir2_Temperature = tmp_ir2;
//			}
//			else
//			{
//				ir2_Temperature = prev_ir2;
//			}
//
//			if (!isnanf(tmp_am2))
//			{
//				prev_am2 = am2_Temperature = tmp_am2;
//			}
//			else
//			{
//				am2_Temperature = prev_am2;
//			}
//
//			/* 3) Reset the error counter on success */
//			ir2ErrCount = 0;
//		}
//		else
//		{
//			/* Device not ready: hold last values */
//			ir2ErrCount++;
//			ir2_Temperature = prev_ir2;
//			am2_Temperature = prev_am2;
//
//			if (ir2ErrCount >= 2U)
//			{
//				/* Two failures in a row: attempt a software reset of I2C4 */
//				ir2ErrCount = 0;
//
//				HAL_I2C_DeInit(&hi2c4);
//				osDelay(10);
//				MX_I2C4_Init();   /* auto-generated init function from CubeMX */
//			}
//		}
//
//
//
//		/* USER CODE BEGIN IRPublish */
//		g_temp_latest.ir1  = ir1_Temperature;
//		g_temp_latest.ir2  = ir2_Temperature;
//		g_temp_latest.amb1 = am1_Temperature;
//		g_temp_latest.amb2 = am2_Temperature;
//		g_temp_latest.bitmap |= BIT_IR1 | BIT_IR2 | BIT_AMB1 | BIT_AMB2;
//
//		TempShare_CheckAndPost();                 /* probably posts each cycle */
//		/* USER CODE END IRPublish */
//
//
//		HAL_GPIO_TogglePin(LED3_GPIO_Port, LED3_Pin);	//Toggle LED3 to show task running
		osDelay(100);
	}
  /* USER CODE END StartIR_TASK */
}

/* USER CODE BEGIN Header_StartReporter_Task */
/**
* @brief Function implementing the Reporter_Task thread.
* @param argument: Not used
* @retval None
*/
/* USER CODE END Header_StartReporter_Task */
void StartReporter_Task(void *argument)
{
  /* USER CODE BEGIN StartReporter_Task */
  /* Infinite loop */
  for(;;)
  {
	  if (osSemaphoreAcquire(reporterSemaphoreHandle, osWaitForever) == osOK)
	  {
		  if (g_report_enable)
		  {
			  uint8_t status = Reporter_SendReport();
			  if (status != 0)
			  {
				  /* handle/report error */
			  }
		  }

		  HAL_GPIO_TogglePin(LED5_GPIO_Port, LED5_Pin);	//Toggle LED5 to show task running
	  }
//	  osDelay(1);
  }
  /* USER CODE END StartReporter_Task */
}

/* USER CODE BEGIN Header_StartLCPollingTask */
/**
* @brief Function implementing the LCPollingTask thread.
* @param argument: Not used
* @retval None
*/
/* USER CODE END Header_StartLCPollingTask */
void StartLCPollingTask(void *argument)
{
  /* USER CODE BEGIN StartLCPollingTask */
  uint8_t last_drdy_state_1 = 0;
  uint8_t last_drdy_state_2 = 0;
  uint8_t current_drdy_state_1 = 0;
  uint8_t current_drdy_state_2 = 0;
  /* Infinite loop */
  for(;;)
  {
	  current_drdy_state_1 = HAL_GPIO_ReadPin(LC1_DOUT_GPIO_Port, LC1_DOUT_Pin);
	  current_drdy_state_2 = HAL_GPIO_ReadPin(LC2_DOUT_GPIO_Port, LC2_DOUT_Pin);

	  if(current_drdy_state_1 == GPIO_PIN_RESET && last_drdy_state_1 != current_drdy_state_1)
	  {
		  if(is_reading_lc_1 != 1)
		  {
			  osSemaphoreRelease(lc1SemaphoreHandle);
		  }
	  }

	  if(current_drdy_state_2 == GPIO_PIN_RESET && last_drdy_state_2 != current_drdy_state_2)
	  {
		  if(is_reading_lc_2 != 1)
		  {
			  osSemaphoreRelease(lc2SemaphoreHandle);
		  }
	  }
	  last_drdy_state_1 = current_drdy_state_1;
	  last_drdy_state_2 = current_drdy_state_2;
	  osDelay(1);
  }
  /* USER CODE END StartLCPollingTask */
}

 /* MPU Configuration */

void MPU_Config(void)
{
  MPU_Region_InitTypeDef MPU_InitStruct = {0};

  /* Disables the MPU */
  HAL_MPU_Disable();

  /** Initializes and configures the Region and the memory to be protected
  */
  MPU_InitStruct.Enable = MPU_REGION_ENABLE;
  MPU_InitStruct.Number = MPU_REGION_NUMBER0;
  MPU_InitStruct.BaseAddress = 0x0;
  MPU_InitStruct.Size = MPU_REGION_SIZE_4GB;
  MPU_InitStruct.SubRegionDisable = 0x87;
  MPU_InitStruct.TypeExtField = MPU_TEX_LEVEL0;
  MPU_InitStruct.AccessPermission = MPU_REGION_NO_ACCESS;
  MPU_InitStruct.DisableExec = MPU_INSTRUCTION_ACCESS_DISABLE;
  MPU_InitStruct.IsShareable = MPU_ACCESS_SHAREABLE;
  MPU_InitStruct.IsCacheable = MPU_ACCESS_NOT_CACHEABLE;
  MPU_InitStruct.IsBufferable = MPU_ACCESS_NOT_BUFFERABLE;

  HAL_MPU_ConfigRegion(&MPU_InitStruct);
  /* Enables the MPU */
  HAL_MPU_Enable(MPU_PRIVILEGED_DEFAULT);

}

/**
  * @brief  Period elapsed callback in non blocking mode
  * @note   This function is called  when TIM1 interrupt took place, inside
  * HAL_TIM_IRQHandler(). It makes a direct call to HAL_IncTick() to increment
  * a global variable "uwTick" used as application time base.
  * @param  htim : TIM handle
  * @retval None
  */
void HAL_TIM_PeriodElapsedCallback(TIM_HandleTypeDef *htim)
{
  /* USER CODE BEGIN Callback 0 */
  /* USER CODE END Callback 0 */
  if (htim->Instance == TIM1)
  {
    HAL_IncTick();
  }
  /* USER CODE BEGIN Callback 1 */

  /* Timer 2 set to trigger every 1ms (ARR = 999, PSC = 99) */
  if (htim == &htim2)
  {
	  /* Prompt reporter task to begin reporting */
	  osSemaphoreRelease(reporterSemaphoreHandle);
  }
  /* USER CODE END Callback 1 */
}

/**
  * @brief  This function is executed in case of error occurrence.
  * @retval None
  */
void Error_Handler(void)
{
  /* USER CODE BEGIN Error_Handler_Debug */
  /* User can add his own implementation to report the HAL error return state */
  __disable_irq();
  while (1)
  {
  }
  /* USER CODE END Error_Handler_Debug */
}
#ifdef USE_FULL_ASSERT
/**
  * @brief  Reports the name of the source file and the source line number
  *         where the assert_param error has occurred.
  * @param  file: pointer to the source file name
  * @param  line: assert_param error line source number
  * @retval None
  */
void assert_failed(uint8_t *file, uint32_t line)
{
  /* USER CODE BEGIN 6 */
  /* User can add his own implementation to report the file name and line number,
     ex: printf("Wrong parameters value: file %s on line %d\r\n", file, line) */
  /* USER CODE END 6 */
}
#endif /* USE_FULL_ASSERT */
