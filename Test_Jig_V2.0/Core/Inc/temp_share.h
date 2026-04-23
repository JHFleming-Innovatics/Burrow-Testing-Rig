#ifndef TEMP_SHARE_H
#define TEMP_SHARE_H

/**
 * @file temp_share.h
 * @brief Shared scratch buffer for temperature readings.
 */

#include <stdint.h>

/* bit masks for the five fields */
#define BIT_MOTOR   (1U << 0)
#define BIT_IR1     (1U << 1)
#define BIT_IR2     (1U << 2)
#define BIT_AMB1    (1U << 3)
#define BIT_AMB2    (1U << 4)
#define ALL_BITS    (BIT_MOTOR | BIT_IR1 | BIT_IR2 | BIT_AMB1 | BIT_AMB2)

/* scratch buffer that the two sensor tasks share */
typedef struct
{
    float   motor;
    float   ir1;
    float   ir2;
    float   amb1;
    float   amb2;
    uint8_t bitmap;     /* which slots are already filled */
} TempScratch;

/* single global instance (defined once in temp_share.c) */
extern TempScratch g_temp_latest;

/* helper that checks bitmap and (if full) ships to the UI queue */
/** Check bitmap and post update when all fields available. */
void TempShare_CheckAndPost(void);

#endif /* TEMP_SHARE_H */
