#include "temp_share.h"

/**
 * @file temp_share.c
 * @brief Implements the temperature scratch buffer helper.
 */
#include "ui_bridge.h"        /* UiTempMsg and queue handle */
#include "cmsis_os2.h"          /* <- gives osMessageQueuePut      */

extern osMessageQueueId_t qUiTempHandle;
TempScratch g_temp_latest;    /* zero-initialised by the linker */

/**
 * @brief Post temperatures to the UI queue when all fields are valid.
 */
void TempShare_CheckAndPost(void)
{
    if (g_temp_latest.bitmap == ALL_BITS)
    {
        UiTempMsg m = {
            .motor = g_temp_latest.motor,
            .ir1   = g_temp_latest.ir1,
            .ir2   = g_temp_latest.ir2,
            .amb1  = g_temp_latest.amb1,
            .amb2  = g_temp_latest.amb2
        };

        /* zero-timeout → drop oldest if queue already full (size = 2) */
        (void)osMessageQueuePut(qUiTempHandle, &m, 0U, 0U);

        g_temp_latest.bitmap = 0U;      /* start next “round” */
    }
}
