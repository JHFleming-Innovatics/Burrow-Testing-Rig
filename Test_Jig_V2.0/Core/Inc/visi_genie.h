/*********************************************************************
 * visi_genie.h
 *
 * Header file for GenieC library. Contains declarations for data
 * structures, constants, function prototypes, and global variables
 * used in the library.
 *
 * In your .c source (e.g. visi_genie.c), you must define the globals:
 *    EventQueueStruct EventQueue;
 *    UserEventHandlerPtr UserHandler;
 *    ... etc ...
 * so that they are only defined once in your project.
 *********************************************************************/

#ifndef VISI_GENIE_H_
#define VISI_GENIE_H_

#ifdef __cplusplus
extern "C" {
#endif

#include <stdint.h>
#include <string.h>

#ifndef bool
#define bool    uint8_t
#endif

#ifndef true
#define true    (1==1)
#define false   (!true)
#endif

#ifndef NULL
#define NULL    0
#endif

#ifndef lowByte
#define lowByte(x) ((uint8_t)((x) & 0xFF))
#endif

#ifndef highByte
#define highByte(x) ((uint8_t)(((x) >> 8) & 0xFF))
#endif

#define GENIE_VERSION       "v1.0.2 - 07-08-2020"
#define DISPLAY_TIMEOUT     2000
#define AUTO_PING_CYCLE     1250
#define GENIE_FRAME_SIZE    6
#define MAX_GENIE_EVENTS    16

// Acknowledgement bytes
#define GENIE_ACK           0x06
#define GENIE_NAK           0x15
// Special command bytes
#define GENIE_PING          0x80
#define GENIE_READY         0x81
#define GENIE_DISCONNECTED  0x82

// -----------------------------------------------------
// Enumerations for commands and objects
// -----------------------------------------------------
typedef enum {
    GENIE_READ_OBJ,
    GENIE_WRITE_OBJ,
    GENIE_WRITE_STR,
    GENIE_WRITE_STRU,
    GENIE_WRITE_CONTRAST,
    GENIE_REPORT_OBJ,
    GENIE_REPORT_EVENT = 7, // 0x07
    GENIEM_WRITE_BYTES,
    GENIEM_WRITE_DBYTES,
    GENIEM_REPORT_BYTES,
    GENIEM_REPORT_DBYTES,
    GENIE_WRITE_INH_LABEL
} GenieCommand;

typedef enum {
    GENIE_OBJ_DIPSW,
    GENIE_OBJ_KNOB,
    GENIE_OBJ_ROCKERSW,
    GENIE_OBJ_ROTARYSW,
    GENIE_OBJ_SLIDER,
    GENIE_OBJ_TRACKBAR,
    GENIE_OBJ_WINBUTTON,
    GENIE_OBJ_ANGULAR_METER,
    GENIE_OBJ_COOL_GAUGE,
    GENIE_OBJ_CUSTOM_DIGITS,
    GENIE_OBJ_FORM,
    GENIE_OBJ_GAUGE,
    GENIE_OBJ_IMAGE,
    GENIE_OBJ_KEYBOARD,
    GENIE_OBJ_LED,
    GENIE_OBJ_LED_DIGITS,
    GENIE_OBJ_METER,
    GENIE_OBJ_STRINGS,
    GENIE_OBJ_THERMOMETER,
    GENIE_OBJ_USER_LED,
    GENIE_OBJ_VIDEO,
    GENIE_OBJ_STATIC_TEXT,
    GENIE_OBJ_SOUND,
    GENIE_OBJ_TIMER,
    GENIE_OBJ_SPECTRUM,
    GENIE_OBJ_SCOPE,
    GENIE_OBJ_TANK,
    GENIE_OBJ_USERIMAGES,
    GENIE_OBJ_PINOUTPUT,
    GENIE_OBJ_PININPUT,
    GENIE_OBJ_4DBUTTON,
    GENIE_OBJ_ANIBUTTON,
    GENIE_OBJ_COLORPICKER,
    GENIE_OBJ_USERBUTTON,
    GENIE_OBJ_MAGIC_RESERVED,
    GENIE_OBJ_SMARTGAUGE,
    GENIE_OBJ_SMARTSLIDER,
    GENIE_OBJ_SMARTKNOB,
    GENIE_OBJ_ILED_DIGITS_H,
    GENIE_OBJ_IANGULAR_METER,
    GENIE_OBJ_IGAUGE,
    GENIE_OBJ_ILABELB,
    GENIE_OBJ_IUSER_GAUGE,
    GENIE_OBJ_IMEDIA_GAUGE,
    GENIE_OBJ_IMEDIA_THERMOMETER,
    GENIE_OBJ_ILED,
    GENIE_OBJ_IMEDIA_LED,
    GENIE_OBJ_ILED_DIGITS_L,
    GENIE_OBJ_ILED_DIGITS,
    GENIE_OBJ_INEEDLE,
    GENIE_OBJ_IRULER,
    GENIE_OBJ_ILED_DIGIT,
    GENIE_OBJ_IBUTTOND,
    GENIE_OBJ_IBUTTONE,
    GENIE_OBJ_IMEDIA_BUTTON,
    GENIE_OBJ_ITOGGLE_INPUT,
    GENIE_OBJ_IDIAL,
    GENIE_OBJ_IMEDIA_ROTARY,
    GENIE_OBJ_IROTARY_INPUT,
    GENIE_OBJ_ISWITCH,
    GENIE_OBJ_ISWITCHB,
    GENIE_OBJ_ISLIDERE,
    GENIE_OBJ_IMEDIA_SLIDER,
    GENIE_OBJ_ISLIDERH,
    GENIE_OBJ_ISLIDERG,
    GENIE_OBJ_ISLIDERF,
    GENIE_OBJ_ISLIDERD,
    GENIE_OBJ_ISLIDERC,
    GENIE_OBJ_ILINEAR_INPUT
} GenieObject;

// For backwards compatibility
#define GENIE_OBJ_ISMARTGAUGE  GENIE_OBJ_SMARTGAUGE
#define GENIE_OBJ_ISMARTSLIDER GENIE_OBJ_SMARTSLIDER
#define GENIE_OBJ_ISMARTKNOB   GENIE_OBJ_SMARTKNOB

// -----------------------------------------------------
// Data structures
// -----------------------------------------------------
typedef struct {
    uint8_t cmd;
    uint8_t object;
    uint8_t index;
    uint8_t data_msb;
    uint8_t data_lsb;
} FrameReportObj;

typedef union {
    float   floatValue;
    int32_t longValue;
    uint32_t ulongValue;
    int16_t wordValue[2];
} FloatLongFrame;

typedef union {
    uint8_t        bytes[GENIE_FRAME_SIZE];
    FrameReportObj reportObject;
} genieFrame;

typedef struct {
    genieFrame   frames[MAX_GENIE_EVENTS];
    uint8_t      rd_index;
    uint8_t      wr_index;
    uint8_t      n_events;
} EventQueueStruct;

// -----------------------------------------------------
// Function Pointer Types
// -----------------------------------------------------
typedef void (*UserEventHandlerPtr) (void);
typedef void (*UserMagicByteHandlerPtr) (uint8_t, uint8_t);
typedef void (*UserMagicDByteHandlerPtr) (uint8_t, uint8_t);
typedef void (*UserDebuggerHandlerPtr) (const char *, ...);

// -----------------------------------------------------
// Global Variables (DECLARATIONS ONLY)
// -----------------------------------------------------

// The event queue structure for incoming frames
extern EventQueueStruct        EventQueue;

// Callback pointers
extern UserEventHandlerPtr     UserHandler;
extern UserMagicByteHandlerPtr UserMagicByteHandler;
extern UserMagicDByteHandlerPtr UserMagicDByteHandler;
extern UserDebuggerHandlerPtr  UserDebuggerHandler;

// Internal flags/states
extern volatile bool           pendingACK;
extern volatile bool           pingRequest;
extern volatile uint8_t        recover_pulse;
extern volatile bool           autoPing;
extern volatile uint16_t       GENIE_CMD_TIMEOUT;
extern volatile uint32_t       autoPingTimer;
extern volatile bool           displayDetected;
extern volatile uint32_t       displayDetectTimer;
extern volatile uint8_t        currentForm;
extern volatile uint8_t        nakInj;
extern volatile uint8_t        badByteCounter;
extern volatile uint32_t       delayedCycles;
extern volatile uint32_t       display_uptime;
extern volatile uint32_t       ping_spacer;
extern volatile bool           genieStart;

// -----------------------------------------------------
// Public Function Prototypes
// -----------------------------------------------------
bool     genieBegin(void);

uint8_t  genieReadObject(uint16_t object, uint16_t index);
uint16_t genieWriteObject(uint16_t object, uint16_t index, uint16_t data);
uint16_t genieWriteShortToIntLedDigits(uint16_t index, int16_t data);
uint16_t genieWriteFloatToIntLedDigits(uint16_t index, float data);
uint16_t genieWriteLongToIntLedDigits(uint16_t index, int32_t data);
uint8_t  genieWriteContrast(uint16_t value);

uint16_t genieWriteStr(uint16_t index, char *string);
uint16_t genieWriteStrU(uint16_t index, uint16_t *string);
uint16_t genieWriteInhLabelDefault(uint16_t index);
uint16_t genieWriteInhLabel(uint16_t index, char *string);

bool     genieEventIs(genieFrame * e, uint8_t cmd, uint8_t object, uint8_t index);
uint16_t genieGetEventData(genieFrame * e);
bool     genieDequeueEvent(genieFrame * buff);

uint8_t  genieDoEvents(void);

void     genieAttachEventHandler(UserEventHandlerPtr handler);
void     genieAttachMagicByteReader(UserMagicByteHandlerPtr handler);
void     genieAttachMagicDoubleByteReader(UserMagicDByteHandlerPtr handler);
void     genieAttachDebugger(UserDebuggerHandlerPtr handler);

bool     genieOnline(void);
uint32_t genieUptime(void);
uint8_t  genieCurrentForm(void);
void     genieActivateForm(uint8_t form);
void     genieRecover(uint8_t pulses);
uint8_t  genieTimeout(uint16_t value);
uint8_t  geniePing(void);
uint16_t genieEnableAutoPing(uint16_t interval);

// Genie Magic functions (ViSi-Genie Pro Only)
#define  genieWriteMagicBytes(index, bytes, len) _genieWriteMagicBytes(index, bytes, len, 0)
uint16_t _genieWriteMagicBytes(uint16_t index, uint8_t *bytes, uint16_t len, uint8_t report);
#define  genieWriteMagicDBytes(index, shorts, len) _genieWriteMagicDBytes(index, shorts, len, 0)
uint16_t _genieWriteMagicDBytes(uint16_t index, uint16_t *shorts, uint16_t len, uint8_t report);

uint8_t  genieGetNextByte(void);
uint16_t genieGetNextDoubleByte(void);

// In visi_genie.h
uint8_t genieEnqueueEvent(uint8_t *data);


// -----------------------------------------------------
// Externally Required Functions (must be implemented by user/platform):
// -----------------------------------------------------
// These must exist in your code to interface with the hardware/OS:
//  - millis() : returns system uptime in ms
//  - genieGetByteCount() : how many bytes are in the serial RX buffer
//  - genieGetByte() : read one byte from RX buffer
//  - geniePeekByte() : peek one byte from RX buffer (don't remove it)
//  - geniePutByte() : write one byte to the serial TX
extern unsigned long millis(void);
extern uint16_t      genieGetByteCount(void);
extern uint8_t       genieGetByte(void);
extern uint8_t       geniePeekByte(void);
extern void          geniePutByte(uint8_t);

#ifdef __cplusplus
}
#endif

#endif /* VISI_GENIE_H_ */
