/* ---------- UI bridge ---------------------------------------------------- */
#ifndef UI_BRIDGE_H
#define UI_BRIDGE_H

/**
 * @file ui_bridge.h
 * @brief Helper API for updating Visi-Genie display widgets.
 */

#include <stdint.h>

/*   Message carried on qUiLoadCell  */
/** Load cell message in grams. */
typedef struct {
    float y_g;        /* LC-Y  weight in grams */
    float z_g;        /* LC-Z  weight in grams */
} UiLoadCellMsg;

/** Helper that ships grams to the display (implemented in ui_bridge.c). */
void UI_LoadCell_Write(const UiLoadCellMsg *msg);


/* ui_bridge.h --------------------------------------------------------- */
/** Accelerometer message (0.1 g units). */
typedef struct {
    int16_t g_x10;      /* acceleration in 0.1 g units, signed */
} UiAccelMsg;

/** Update accelerometer widgets. */
void UI_Accel_Write(const UiAccelMsg *s);

typedef struct
{
    float motor;
    float ir1;
    float ir2;
    float amb1;
    float amb2;
} UiTempMsg;

/** Update temperature widgets. */
void UI_Temp_Write(float motor,
                   float ir1,   float ir2,
                   float amb1,  float amb2);

static uint16_t temp_to_u16(float t);

#endif /* UI_BRIDGE_H */
