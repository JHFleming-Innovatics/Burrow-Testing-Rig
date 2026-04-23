/* ui_bridge.c */
/**
 * @file ui_bridge.c
 * @brief High-level helpers for updating the LCD.
 */
#include "visi_genie.h"
#include "ui_object_indices.h"
#include "ui_bridge.h"
#include <stdio.h>
#include <stdint.h>
#include <stdbool.h>
#include "math.h"

/**
 * @brief Write load cell values to the display.
 */
void UI_LoadCell_Write(const UiLoadCellMsg *msg)
{
    char buf[16];  /* plenty of room for “‐1234.56” and NUL */

    /* ---- LC-Y: format as two decimals (e.g. “12.34”) ---- */
    (void)snprintf(buf, sizeof(buf), "%.1f", msg->y_g);
    genieWriteStr(IDX_STR_HOME_LCY, buf);   /* Home form */
    genieWriteStr(IDX_STR_FS_LCY,   buf);   /* Force-Sensors form */

    /* ---- LC-Z: same idea ---- */
    (void)snprintf(buf, sizeof(buf), "%.1f", msg->z_g);
    genieWriteStr(IDX_STR_HOME_LCZ, buf);
    genieWriteStr(IDX_STR_FS_LCZ,   buf);
}

/** Clip a 32-bit value to the int16_t range. */
static int16_t clip_i16(int32_t v, int16_t lo, int16_t hi)
{
    if (v < lo) { return lo; }
    if (v > hi) { return hi; }
    return (int16_t)v;
}

/** Update accelerometer digits. */
void UI_Accel_Write(const UiAccelMsg *s)
{
    int16_t g100 = clip_i16(s->g_x10, -5000.0, 5000.0);   /* –1999 … +1999 g */

    /* ----- numeric widgets (0x0F) ----------------------------------- */
    genieWriteObject(GENIE_OBJ_LED_DIGITS, IDX_LD_HOME_ACC, (uint16_t)g100);
    genieWriteObject(GENIE_OBJ_LED_DIGITS, IDX_LD_ACC,      (uint16_t)g100);

}

//static uint16_t clip_temp10(float t_c)
//{
//    /* Display range 0 … 150 °C (0.1 °C resolution) */
//    if (t_c <   0.0f) { t_c =   0.0f; }
//    if (t_c > 150.0f) { t_c = 150.0f; }
//    return (uint16_t)lroundf(t_c * 10.0f);
//
//}

/* ui_bridge.c --------------------------------------------------------- */
static uint16_t temp_to_u16(float t)
{
    /* allow –40.0 … +150.0  (widget shows –40.0 … 150.0) */
    if (t > 150.0f) { t = 150.0f; }
    if (t < -40.0f) { t = -40.0f; }

    /* 0.1 °C resolution, keep sign in two’s-complement */
    return (uint16_t)(int16_t)lroundf(t * 100.0f);
}



/** Update all temperature widgets on the display. */
void UI_Temp_Write(float motor,
                   float ir1,  float ir2,
                   float amb1, float amb2)
{
    /* ------------- Home form --------------------------------------- */
    genieWriteObject(GENIE_OBJ_LED_DIGITS, IDX_LD_HOME_MOTOR, temp_to_u16(motor));
    genieWriteObject(GENIE_OBJ_LED_DIGITS, IDX_LD_HOME_IR1,   temp_to_u16(ir1));
    genieWriteObject(GENIE_OBJ_LED_DIGITS, IDX_LD_HOME_IR2,   temp_to_u16(ir2));

    /* ------------- Form-2 digits ----------------------------------- */
    genieWriteObject(GENIE_OBJ_LED_DIGITS, IDX_LD_T2_MOTOR, temp_to_u16(motor));
    genieWriteObject(GENIE_OBJ_LED_DIGITS, IDX_LD_T2_IR1,   temp_to_u16(ir1));
    genieWriteObject(GENIE_OBJ_LED_DIGITS, IDX_LD_T2_IR2,   temp_to_u16(ir2));
    genieWriteObject(GENIE_OBJ_LED_DIGITS, IDX_LD_T2_AMB1,  temp_to_u16(amb1));
    genieWriteObject(GENIE_OBJ_LED_DIGITS, IDX_LD_T2_AMB2,  temp_to_u16(amb2));

//    /* ------------- Thermometer bars (0 … 150 °C only) -------------- */
//    uint16_t motor_bar = (motor < 0.0f) ? 0U : temp_to_u16(motor);
//    uint16_t ir1_bar   = (ir1   < 0.0f) ? 0U : temp_to_u16(ir1);
//    uint16_t ir2_bar   = (ir2   < 0.0f) ? 0U : temp_to_u16(ir2);

    genieWriteObject(GENIE_OBJ_THERMOMETER, IDX_THM_MOTOR, motor);
    genieWriteObject(GENIE_OBJ_THERMOMETER, IDX_THM_IR1,   ir1);
    genieWriteObject(GENIE_OBJ_THERMOMETER, IDX_THM_IR2,   ir2);

}

