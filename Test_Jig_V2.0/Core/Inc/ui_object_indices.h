/* ui_object_indices.h  – only the indices that MCU code touches  */
#ifndef UI_OBJECT_INDICES_H
#define UI_OBJECT_INDICES_H

/* -------- Form-0 (Home) -------- */
#define IDX_STR_HOME_LCY      0U   /* Strings0  */
#define IDX_STR_HOME_LCZ      1U   /* Strings1  */
#define IDX_LD_HOME_ACC       3U    /*  LedDigits3  */
#define IDX_LD_HOME_MOTOR      0U     /* LedDigits0  */
#define IDX_LD_HOME_IR1        1U     /* LedDigits1  */
#define IDX_LD_HOME_IR2        2U     /* LedDigits2  */
#define IDX_BTN_HOME_ONOFF		0U	/*On & Off Switch */

/* -------- Form-1 (Force Sensors) */
#define IDX_STR_FS_LCY        3U   /* Strings3  */
#define IDX_STR_FS_LCZ        4U   /* Strings4  */
#define IDX_BTN_TARE_Y        4U    /* Winbutton4 on Form 1, labeled “Tare Y” */
#define IDX_BTN_TARE_Z        5U    /* Winbutton5 on Form 1, labeled “Tare Z” */
#define IDX_BTN_CAL_Y         6U    /* Winbutton6, labeled “Calibrate Y” */
#define IDX_BTN_CAL_Z         7U    /* Winbutton7, labeled “Calibrate Z” */
#define IDX_KBD_LC_WEIGHT     0U   /* Keyboard0 on Form 1, for entering grams */



/* Form-2 (Temp Sensors) */
#define IDX_LD_T2_MOTOR        4U     /* LedDigits4  */
#define IDX_LD_T2_IR1          5U     /* LedDigits5  */
#define IDX_LD_T2_IR2          6U     /* LedDigits6  */
#define IDX_LD_T2_AMB2         7U     /* LedDigits7  */
#define IDX_LD_T2_AMB1         8U     /* LedDigits8  */


/* Thermometer widgets (Form-2 “Temp Sensors”) */
#define IDX_THM_MOTOR    2U    /* Workshop: Thermometer0 under “Motor:”  */
#define IDX_THM_IR1      0U    /* Workshop: Thermometer1 under “IR1:”    */
#define IDX_THM_IR2      1U    /* Workshop: Thermometer2 under “IR2:”    */


/* Form-3 (Accelerometer) */
#define IDX_LD_ACC          9U      /* LedDigits9   on Form-3           */
#define IDX_SCOPE_ACC       0U      /* Scope0        on Form-3           */


#endif /* UI_OBJECT_INDICES_H */
