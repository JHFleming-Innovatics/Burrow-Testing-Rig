/*********************************************************************
 * visi_genie.c
 *
 * Implementation of the GenieC library for 4D Systems Visi-Genie displays.
 * Defines global variables (once) and implements all public functions
 * declared in visi_genie.h.
 *
 * Make sure in visi_genie.h, you have:
 *
 * extern EventQueueStruct EventQueue;
 * extern UserEventHandlerPtr UserHandler;
 * extern UserMagicByteHandlerPtr UserMagicByteHandler;
 * extern UserMagicDByteHandlerPtr UserMagicDByteHandler;
 * extern UserDebuggerHandlerPtr UserDebuggerHandler;
 * extern volatile bool pendingACK;
 * extern volatile bool pingRequest;
 * extern volatile uint8_t recover_pulse;
 * extern volatile bool autoPing;
 * extern volatile uint16_t GENIE_CMD_TIMEOUT;
 * extern volatile uint32_t autoPingTimer;
 * extern volatile bool displayDetected;
 * extern volatile uint32_t displayDetectTimer;
 * extern volatile uint8_t currentForm;
 * extern volatile uint8_t nakInj;
 * extern volatile uint8_t badByteCounter;
 * extern volatile uint32_t delayedCycles;
 * extern volatile uint32_t display_uptime;
 * extern volatile uint32_t ping_spacer;
 * extern volatile bool genieStart;
 *
 * Then only in THIS file do you define them (as shown below).
 *********************************************************************/

#include "visi_genie.h"

// --------------------------------------------------------------------
// Global Variables (Definitions)
// --------------------------------------------------------------------
EventQueueStruct        EventQueue;

UserEventHandlerPtr     UserHandler            = NULL;
UserMagicByteHandlerPtr UserMagicByteHandler   = NULL;
UserMagicDByteHandlerPtr UserMagicDByteHandler = NULL;
UserDebuggerHandlerPtr  UserDebuggerHandler    = NULL;

volatile bool           pendingACK         = false;
volatile bool           pingRequest        = false;
volatile uint8_t        recover_pulse      = 50;
volatile bool           autoPing           = false;
volatile uint16_t       GENIE_CMD_TIMEOUT  = 1250;
volatile uint32_t       autoPingTimer      = 0;
volatile bool           displayDetected    = false;
volatile uint32_t       displayDetectTimer = 0;
volatile uint8_t        currentForm        = (uint8_t)-1;
volatile uint8_t        nakInj             = 0;
volatile uint8_t        badByteCounter     = 0;
volatile uint32_t       delayedCycles      = 0;
volatile uint32_t       display_uptime     = 0;
volatile uint32_t       ping_spacer        = 0;
volatile bool           genieStart         = false;

// --------------------------------------------------------------------
// Public Functions
// --------------------------------------------------------------------

bool genieBegin() {

    // Initialize library state
    pendingACK         = false;
    pingRequest        = false;
    recover_pulse      = 50;
    autoPing           = false;
    GENIE_CMD_TIMEOUT  = 1250;
    autoPingTimer      = 0;
    displayDetected    = false;
    displayDetectTimer = 0;
    currentForm        = (uint8_t)-1;
    nakInj             = 0;
    badByteCounter     = 0;
    delayedCycles      = 0;
    display_uptime     = 0;
    ping_spacer        = 0;
    genieStart         = true;

    // Nullify callbacks
    UserHandler            = NULL;
    UserMagicByteHandler   = NULL;
    UserMagicDByteHandler  = NULL;
    UserDebuggerHandler    = NULL;

    // Start uptime timer
    display_uptime = millis();
    genieStart     = true;

    // Request which form is active
    genieReadObject(GENIE_OBJ_FORM, 0);

    // Wait up to 250 ms for a response
    uint32_t timeout_start = millis();
    while ( (millis() - timeout_start) <= 250 ) {
        // If we get a GENIE_REPORT_OBJ and genieStart was cleared, display responded
        if ((genieDoEvents() == GENIE_REPORT_OBJ) && !genieStart) {
            return true;  // Online
        }
    }

    // Timed out => display offline
    displayDetected = false;
    return false;
}

uint8_t genieReadObject(uint16_t object, uint16_t index) {
    if (!displayDetected) {
        return (uint8_t)-1;
    }
    uint8_t checksum;
    geniePutByte((uint8_t)GENIE_READ_OBJ);
    checksum = (uint8_t)GENIE_READ_OBJ;

    geniePutByte((uint8_t)object);
    checksum ^= (uint8_t)object;

    geniePutByte((uint8_t)index);
    checksum ^= (uint8_t)index;

    geniePutByte(checksum);

    return 0;
}

uint16_t genieWriteObject(uint16_t object, uint16_t index, uint16_t data) {
    if (!displayDetected) {
        return (uint16_t)-1;
    }

    uint8_t checksum;
    pendingACK = true;

    geniePutByte((uint8_t)GENIE_WRITE_OBJ);
    checksum = (uint8_t)GENIE_WRITE_OBJ;

    geniePutByte((uint8_t)object);
    checksum ^= (uint8_t)object;

    geniePutByte((uint8_t)index);
    checksum ^= (uint8_t)index;

    geniePutByte(highByte(data));
    checksum ^= highByte(data);

    geniePutByte(lowByte(data));
    checksum ^= lowByte(data);

    geniePutByte(checksum);

    uint32_t timeout_write = millis();
    while ((millis() - timeout_write) <= GENIE_CMD_TIMEOUT) {
        uint8_t command_return = genieDoEvents();
        if (command_return == GENIE_ACK) {
            return 1;
        }
        if (command_return == GENIE_NAK) {
            return 0;
        }
    }

    // Timed out
    if (UserDebuggerHandler != 0) {
        UserDebuggerHandler("Write Object didn't receive any reply\r\n");
    }
    displayDetectTimer = millis() + DISPLAY_TIMEOUT + 10000; // manual disconnect
    return (uint16_t)-1;
}

uint16_t genieWriteShortToIntLedDigits (uint16_t index, int16_t data) {
    return genieWriteObject(GENIE_OBJ_ILED_DIGITS_L, index, (uint16_t)data);
}

uint16_t genieWriteFloatToIntLedDigits (uint16_t index, float data) {
    FloatLongFrame frame;
    frame.floatValue = data;

    uint16_t retval = genieWriteObject(GENIE_OBJ_ILED_DIGITS_H, index, (uint16_t)frame.wordValue[1]);
    if (retval == 1) {
        return retval;
    }
    return genieWriteObject(GENIE_OBJ_ILED_DIGITS_L, index, (uint16_t)frame.wordValue[0]);
}

uint16_t genieWriteLongToIntLedDigits (uint16_t index, int32_t data) {
    FloatLongFrame frame;
    frame.longValue = data;

    uint16_t retval = genieWriteObject(GENIE_OBJ_ILED_DIGITS_H, index, (uint16_t)frame.wordValue[1]);
    if (retval == 1) {
        return retval;
    }
    return genieWriteObject(GENIE_OBJ_ILED_DIGITS_L, index, (uint16_t)frame.wordValue[0]);
}

uint8_t genieWriteContrast(uint16_t value) {
    if (!displayDetected) {
        return (uint8_t)-1;
    }

    uint8_t checksum;
    pendingACK = true;

    geniePutByte((uint8_t)GENIE_WRITE_CONTRAST);
    checksum = (uint8_t)GENIE_WRITE_CONTRAST;

    geniePutByte((uint8_t)value);
    checksum ^= (uint8_t)value;

    geniePutByte(checksum);

    uint32_t timeout_write = millis();
    while ((millis() - timeout_write) <= GENIE_CMD_TIMEOUT) {
        uint8_t command_return = genieDoEvents();
        if (command_return == GENIE_ACK) {
            return 1;
        }
        if (command_return == GENIE_NAK) {
            return 0;
        }
    }

    if (UserDebuggerHandler != 0) {
        UserDebuggerHandler("Write Contrast didn't receive any reply\r\n");
    }
    displayDetectTimer = millis() + DISPLAY_TIMEOUT + 10000; // manual disconnect
    return (uint8_t)-1;
}

uint16_t genieWriteStr(uint16_t index, char *string) {
    if (!displayDetected) {
        return (uint16_t)-1;
    }

    char* p;
    uint8_t checksum;
    pendingACK = true;

    int len = strlen(string);
    if (len > 255) {
        return (uint16_t)-1;
    }

    geniePutByte((uint8_t)GENIE_WRITE_STR);
    checksum = (uint8_t)GENIE_WRITE_STR;

    geniePutByte((uint8_t)index);
    checksum ^= (uint8_t)index;

    geniePutByte((uint8_t)len);
    checksum ^= (uint8_t)len;

    for (p = string; *p; ++p) {
        geniePutByte((uint8_t)(*p));
        checksum ^= (uint8_t)(*p);
    }
    geniePutByte(checksum);

    uint32_t timeout_write = millis();
    while ((millis() - timeout_write) <= GENIE_CMD_TIMEOUT) {
        uint8_t command_return = genieDoEvents();
        if (command_return == GENIE_ACK) {
            return 1;
        }
        if (command_return == GENIE_NAK) {
            return 0;
        }
    }

    if (UserDebuggerHandler != 0) {
        UserDebuggerHandler("Write String didn't receive any reply\r\n");
    }
    return (uint16_t)-1;
}

uint16_t genieWriteStrU(uint16_t index, uint16_t *string) {
    if (!displayDetected) {
        return (uint16_t)-1;
    }

    uint16_t *p = string;
    int len = 0;
    while (*p++) {
        len++;
    }

    uint8_t checksum;
    pendingACK = true;

    geniePutByte((uint8_t)GENIE_WRITE_STRU);
    checksum = (uint8_t)GENIE_WRITE_STRU;

    geniePutByte((uint8_t)index);
    checksum ^= (uint8_t)index;

    geniePutByte((uint8_t)len);
    checksum ^= (uint8_t)len;

    p = string; // reset pointer
    while (*p) {
        geniePutByte((uint8_t)((*p) >> 8));
        checksum ^= (uint8_t)((*p) >> 8);

        geniePutByte((uint8_t)((*p) & 0xFF));
        checksum ^= (uint8_t)((*p) & 0xFF);

        p++;
    }

    geniePutByte(checksum);

    uint32_t timeout_write = millis();
    while ((millis() - timeout_write) <= GENIE_CMD_TIMEOUT) {
        uint8_t command_return = genieDoEvents();
        if (command_return == GENIE_ACK) {
            return 1;
        }
        if (command_return == GENIE_NAK) {
            return 0;
        }
    }

    if (UserDebuggerHandler != 0) {
        UserDebuggerHandler("Write Unicode String didn't receive any reply\r\n");
    }
    return (uint16_t)-1;
}

uint16_t genieWriteInhLabelDefault(uint16_t index) {
    // Write -1 to ILABELB => rest to default
    return genieWriteObject(GENIE_OBJ_ILABELB, index, (uint16_t)-1);
}

uint16_t genieWriteInhLabel(uint16_t index, char *string) {
    if (!displayDetected) {
        return (uint16_t)-1;
    }

    char *p;
    uint8_t checksum;
    pendingACK = true;

    int len = strlen(string);
    if (len > 255) {
        return (uint16_t)-1;
    }

    geniePutByte((uint8_t)GENIE_WRITE_INH_LABEL);
    checksum = (uint8_t)GENIE_WRITE_INH_LABEL;

    geniePutByte((uint8_t)index);
    checksum ^= (uint8_t)index;

    geniePutByte((uint8_t)len);
    checksum ^= (uint8_t)len;

    for (p = string; *p; ++p) {
        geniePutByte((uint8_t)(*p));
        checksum ^= (uint8_t)(*p);
    }

    geniePutByte(checksum);

    uint32_t timeout_write = millis();
    while ((millis() - timeout_write) <= GENIE_CMD_TIMEOUT) {
        uint8_t command_return = genieDoEvents();
        if (command_return == GENIE_ACK) {
            return 1;
        }
        if (command_return == GENIE_NAK) {
            return 0;
        }
    }

    if (UserDebuggerHandler != 0) {
        UserDebuggerHandler("Write String didn't receive any reply\r\n");
    }
    return (uint16_t)-1;
}

bool genieEventIs(genieFrame * e, uint8_t cmd, uint8_t object, uint8_t index) {
    return ( e->reportObject.cmd    == cmd    &&
             e->reportObject.object == object &&
             e->reportObject.index  == index  );
}

uint16_t genieGetEventData(genieFrame * e) {
    return (uint16_t)((e->reportObject.data_msb << 8) + e->reportObject.data_lsb);
}

bool genieDequeueEvent(genieFrame * buff) {
    if (EventQueue.n_events > 0) {
        memcpy(buff, &EventQueue.frames[EventQueue.rd_index], GENIE_FRAME_SIZE);
        EventQueue.rd_index++;
        EventQueue.rd_index &= (uint8_t)(MAX_GENIE_EVENTS - 1);
        EventQueue.n_events--;
    }
    return false;
}

uint8_t genieDoEvents() {
    // Keep LCD connection alive
    geniePing();

    uint8_t rx_data[6];
    uint8_t checksumVerify;

    // -------------------------------------------
    // Check user code latency (delayedCycles)
    // -------------------------------------------
    if ((millis() - delayedCycles) >= DISPLAY_TIMEOUT) {
        displayDetectTimer = millis();
    }
    delayedCycles = millis();

    // -------------------------------------------
    // Check if display is online, but timed out
    // -------------------------------------------
    if (genieOnline()) {
        if ((millis() - displayDetectTimer) > DISPLAY_TIMEOUT) {
            displayDetectTimer = millis();
            displayDetected = false;
            pingRequest = false;

            rx_data[0] = GENIE_PING;
            rx_data[1] = GENIE_DISCONNECTED;
            rx_data[2] = 0;
            rx_data[3] = 0;
            rx_data[4] = 1;
            rx_data[5] = 0;

            if (UserDebuggerHandler != 0) {
                UserDebuggerHandler("Display was not responding for quite a while. Is it disconnected?\r\n");
            }
            genieEnqueueEvent(rx_data);
            currentForm = (uint8_t)-1;
            return (uint8_t)-1;
        }
    }
    else {
        // Not online?
        pendingACK     = false;
        currentForm    = (uint8_t)-1;
        display_uptime = 0;
    }

    // -------------------------------------------
    // Main State Machine: parse incoming bytes
    // -------------------------------------------
    if (genieGetByteCount() > 0) {
        uint8_t b = geniePeekByte();

        // If not detected, and we see GENIEM_REPORT_BYTES / DBYTES, ignore them
        if ((!displayDetected) && ((b == GENIEM_REPORT_BYTES) || (b == GENIEM_REPORT_DBYTES))) {
            b = 0xFF;  // force as bad byte
        }

        switch (b) {

        case GENIE_ACK:
            displayDetectTimer = millis();
            (void)genieGetByte(); // remove ACK
            badByteCounter = 0;
            pendingACK     = false;
            nakInj         = 0;
            return GENIE_ACK;

        case GENIE_NAK:
            displayDetectTimer = millis();
            (void)genieGetByte(); // remove NAK
            nakInj++;
            while (geniePeekByte() == GENIE_NAK) {
                (void)genieGetByte();
            }
            if (nakInj >= 2) {
                nakInj = 0;
                geniePutByte(0xFF); // attempt recovery
            }
            pendingACK = false;
            return GENIE_NAK;

        case GENIEM_REPORT_BYTES:
            if (genieGetByteCount() < 3) break;
            rx_data[0] = genieGetByte();
            rx_data[1] = genieGetByte();
            rx_data[2] = genieGetByte();
            displayDetectTimer = millis();
            badByteCounter = 0;

            if (UserMagicByteHandler != NULL) {
                UserMagicByteHandler(rx_data[1], rx_data[2]);
            }
            else {
                // If no handler, consume the payload to skip it
                for (int i = 0; i < rx_data[2]; i++) {
                    (void)genieGetByte();
                }
            }
            (void)genieGetNextByte(); // consume trailing checksum or byte
            return GENIEM_REPORT_BYTES;

        case GENIEM_REPORT_DBYTES:
            if (genieGetByteCount() < 3) break;
            rx_data[0] = genieGetByte();
            rx_data[1] = genieGetByte();
            rx_data[2] = genieGetByte();
            displayDetectTimer = millis();
            badByteCounter = 0;

            if (UserMagicDByteHandler != NULL) {
                UserMagicDByteHandler(rx_data[1], rx_data[2]);
            }
            else {
                for (int i = 0; i < (2 * rx_data[2]); i++) {
                    (void)genieGetByte();
                }
            }
            (void)genieGetNextByte();
            return GENIEM_REPORT_DBYTES;

        case GENIE_REPORT_EVENT: // 0x07
            if (genieGetByteCount() < 6) break; // wait for entire frame
            rx_data[0] = genieGetByte();
            rx_data[1] = genieGetByte();
            rx_data[2] = genieGetByte();
            rx_data[3] = genieGetByte();
            rx_data[4] = genieGetByte();
            rx_data[5] = genieGetByte();

            checksumVerify = rx_data[0];
            checksumVerify ^= rx_data[1];
            checksumVerify ^= rx_data[2];
            checksumVerify ^= rx_data[3];
            checksumVerify ^= rx_data[4];

            if (checksumVerify != rx_data[5]) {
                // bad CRC
                return 0;
            }

            displayDetectTimer = millis();
            badByteCounter = 0;
            if (rx_data[1] == GENIE_OBJ_FORM) {
                currentForm = rx_data[2];
            }
            genieEnqueueEvent(rx_data);
            return GENIE_REPORT_EVENT;

        case GENIE_REPORT_OBJ: // 0x06
            if (genieGetByteCount() < 6) break;
            rx_data[0] = genieGetByte();
            rx_data[1] = genieGetByte();
            rx_data[2] = genieGetByte();
            rx_data[3] = genieGetByte();
            rx_data[4] = genieGetByte();
            rx_data[5] = genieGetByte();

            checksumVerify = rx_data[0];
            checksumVerify ^= rx_data[1];
            checksumVerify ^= rx_data[2];
            checksumVerify ^= rx_data[3];
            checksumVerify ^= rx_data[4];

            if (checksumVerify != rx_data[5]) {
                if (UserDebuggerHandler != 0) {
                    UserDebuggerHandler("Genie Report Object has bad CRC\r\n");
                }
                return 0;
            }

            displayDetectTimer = millis();
            badByteCounter = 0;

            // If it's a form, update current form
            if (rx_data[1] == GENIE_OBJ_FORM) {
                currentForm = rx_data[4];
                if (UserDebuggerHandler != 0) {
                    UserDebuggerHandler("Got Current Form\r\n");
                }
            }

            // Possibly handle autoPing or pingRequest
            if ((autoPing || pingRequest) && rx_data[1] == GENIE_OBJ_FORM) {
                if (autoPing) {
                    autoPing = false;
                    if (!displayDetected) {
                        // We were disconnected, now reconnected
                        display_uptime = millis();
                        rx_data[0] = GENIE_PING;
                        rx_data[1] = GENIE_READY;
                        rx_data[2] = 0;
                        rx_data[3] = 0;
                        rx_data[4] = 0;
                        rx_data[5] = 0;
                        genieEnqueueEvent(rx_data);

                        // Clear any stray bytes
                        while (genieGetByteCount() > 0) {
                            (void)genieGetByte();
                        }
                        displayDetected = true;
                    }
                    if (genieStart) {
                        genieStart = false;
                        return GENIE_REPORT_OBJ;
                    }
                    break;
                }
                if (pingRequest) {
                    pingRequest = false;
                    rx_data[0] = GENIE_PING;
                    rx_data[1] = GENIE_ACK;
                    rx_data[2] = 0;
                    rx_data[3] = 0;
                    rx_data[4] = 0;
                    rx_data[5] = 0;
                    genieEnqueueEvent(rx_data);
                }
                break;
            }

            genieEnqueueEvent(rx_data);
            return GENIE_REPORT_OBJ;

        default:
            // Unknown byte => shift it out
            (void)genieGetByte();
            badByteCounter++;
            if (badByteCounter > 10) {
                badByteCounter = 0;
                if (UserDebuggerHandler != 0) {
                    UserDebuggerHandler("Bad bytes received. Manual disconnect\r\n");
                }
                displayDetectTimer = millis() + DISPLAY_TIMEOUT + 10000;
            }
            return GENIE_NAK;
        }
    }

    if ((!pendingACK) && (EventQueue.n_events > 0) && (UserHandler != NULL)) {
        UserHandler();
    }
    return 0;
}

void genieAttachDebugger(UserDebuggerHandlerPtr handler) {
    UserDebuggerHandler = handler;
}

void genieAttachEventHandler(UserEventHandlerPtr handler) {
    UserHandler = handler;

    uint8_t rx_data[6];

    if (displayDetected) {
        rx_data[0] = GENIE_PING;
        rx_data[1] = GENIE_READY;
        rx_data[2] = 0;
        rx_data[3] = 0;
        rx_data[4] = 0;
        rx_data[5] = 0;
    }
    else {
        rx_data[0] = GENIE_PING;
        rx_data[1] = GENIE_DISCONNECTED;
        rx_data[2] = 0;
        rx_data[3] = 0;
        rx_data[4] = 0;
        rx_data[5] = 0;
        if (UserDebuggerHandler != 0) {
            UserDebuggerHandler("Display was disconnected while attaching event handler\r\n");
        }
    }
    genieEnqueueEvent(rx_data);
}

void genieAttachMagicByteReader(UserMagicByteHandlerPtr handler) {
    UserMagicByteHandler = handler;
}

void genieAttachMagicDoubleByteReader(UserMagicDByteHandlerPtr handler) {
    UserMagicDByteHandler = handler;
}

bool genieOnline() {
    return displayDetected;
}

uint32_t genieUptime() {
    if (displayDetected) {
        return (millis() - display_uptime);
    }
    return 0;
}

uint8_t genieCurrentForm() {
    return currentForm;
}

void genieActivateForm(uint8_t form) {
    genieWriteObject(GENIE_OBJ_FORM, form, 0);
}

void genieRecover(uint8_t pulses) {
    recover_pulse = pulses;
}

uint8_t genieTimeout(uint16_t value) {
    if (value < 50) {
        return 0;
    }
    GENIE_CMD_TIMEOUT = value;
    return 1;
}

uint8_t geniePing() {
    uint16_t geniePingTimerChanger;
    if (displayDetected) {
        geniePingTimerChanger = AUTO_PING_CYCLE;
    } else {
        geniePingTimerChanger = recover_pulse;
    }

    if ((millis() - autoPingTimer) > geniePingTimerChanger) {
        autoPingTimer = millis();
        autoPing = true;

        uint8_t checksum;
        geniePutByte((uint8_t)GENIE_READ_OBJ);
        checksum = (uint8_t)GENIE_READ_OBJ;

        geniePutByte((uint8_t)GENIE_OBJ_FORM);
        checksum ^= (uint8_t)GENIE_OBJ_FORM;

        geniePutByte((uint8_t)0x00);
        checksum ^= (uint8_t)0x00;

        geniePutByte(checksum);

        if (UserDebuggerHandler != 0) {
            UserDebuggerHandler("Sending Read Form as Ping\r\n");
        }
    }
    return 1;
}

uint16_t genieEnableAutoPing(uint16_t interval) {
    if (displayDetected) {
        if ((millis() - ping_spacer) < interval) {
            return 0;
        }
        ping_spacer = millis();
        pingRequest = true;

        uint8_t checksum;
        geniePutByte((uint8_t)GENIE_READ_OBJ);
        checksum = (uint8_t)GENIE_READ_OBJ;

        geniePutByte((uint8_t)GENIE_OBJ_FORM);
        checksum ^= (uint8_t)GENIE_OBJ_FORM;

        geniePutByte((uint8_t)0x00);
        checksum ^= (uint8_t)0x00;

        geniePutByte(checksum);

        return 1;
    }
    else {
        if ((millis() - ping_spacer) > interval) {
            ping_spacer = millis();
            uint8_t rx_data[6];
            rx_data[0] = GENIE_PING;
            rx_data[1] = GENIE_NAK;
            rx_data[2] = 0;
            rx_data[3] = 0;
            rx_data[4] = 0;
            rx_data[5] = 0;
            genieEnqueueEvent(rx_data);
        }
    }
    return 0;
}

// Genie Magic functions (ViSi-Genie Pro Only)

uint16_t _genieWriteMagicBytes(uint16_t index, uint8_t *bytes, uint16_t len, uint8_t report) {
    if (!displayDetected) {
        return (uint16_t)-1;
    }

    uint8_t checksum;
    geniePutByte((uint8_t)GENIEM_WRITE_BYTES);
    checksum = (uint8_t)GENIEM_WRITE_BYTES;

    geniePutByte((uint8_t)index);
    checksum ^= (uint8_t)index;

    geniePutByte((uint8_t)len);
    checksum ^= (uint8_t)len;

    for (int i = 0; i < len; i++) {
        geniePutByte(bytes[i]);
        checksum ^= bytes[i];
    }
    geniePutByte(checksum);

    if (!report) {
        return 1;
    }
    pendingACK = true;

    uint32_t timeout_write = millis();
    while ((millis() - timeout_write) <= GENIE_CMD_TIMEOUT) {
        uint8_t command_return = genieDoEvents();
        if (command_return == GENIE_ACK) {
            return 1;
        }
        if (command_return == GENIE_NAK) {
            return 0;
        }
    }

    if (UserDebuggerHandler != 0) {
        UserDebuggerHandler("Write Magic Bytes didn't receive any reply\r\n");
    }
    displayDetectTimer = millis() + DISPLAY_TIMEOUT + 10000; // manual disconnect
    return (uint16_t)-1;
}

uint16_t _genieWriteMagicDBytes(uint16_t index, uint16_t *shorts, uint16_t len, uint8_t report) {
    if (!displayDetected) {
        return (uint16_t)-1;
    }

    uint8_t checksum;
    geniePutByte((uint8_t)GENIEM_WRITE_DBYTES);
    checksum = (uint8_t)GENIEM_WRITE_DBYTES;

    geniePutByte((uint8_t)index);
    checksum ^= (uint8_t)index;

    geniePutByte((uint8_t)len);
    checksum ^= (uint8_t)len;

    for (int i = 0; i < len; i++) {
        geniePutByte((uint8_t)(shorts[i] >> 8));
        checksum ^= (uint8_t)(shorts[i] >> 8);

        geniePutByte((uint8_t)(shorts[i] & 0xFF));
        checksum ^= (uint8_t)(shorts[i] & 0xFF);
    }
    geniePutByte(checksum);

    if (!report) {
        return 1;
    }
    pendingACK = true;

    uint32_t timeout_write = millis();
    while ((millis() - timeout_write) <= GENIE_CMD_TIMEOUT) {
        uint8_t command_return = genieDoEvents();
        if (command_return == GENIE_ACK) {
            return 1;
        }
        if (command_return == GENIE_NAK) {
            return 0;
        }
    }

    if (UserDebuggerHandler != 0) {
        UserDebuggerHandler("Write Magic Double Bytes didn't receive any reply\r\n");
    }
    displayDetectTimer = millis() + DISPLAY_TIMEOUT + 10000; // manual disconnect
    return (uint16_t)-1;
}

uint8_t genieGetNextByte(void) {
    if (!displayDetected) {
        return (uint8_t)-1;
    }
    uint8_t rx_data[6];
    uint32_t timeout = millis();

    while (genieGetByteCount() < 1) {
        delayedCycles = millis();
        displayDetectTimer = millis();

        if ((millis() - timeout) >= 2000) {
            displayDetectTimer = millis();
            displayDetected = false;

            while (genieGetByteCount() > 0) {
                (void)genieGetByte();
            }
            rx_data[0] = GENIE_PING;
            rx_data[1] = GENIE_DISCONNECTED;
            rx_data[2] = 0;
            rx_data[3] = 0;
            rx_data[4] = 0;
            rx_data[5] = 0;

            if (UserDebuggerHandler != 0) {
                UserDebuggerHandler("Display was disconnected while waiting for next byte\r\n");
            }
            genieEnqueueEvent(rx_data);
            return (uint8_t)-1;
        }
    }

    delayedCycles = millis();
    displayDetectTimer = millis();
    return genieGetByte();
}

uint16_t genieGetNextDoubleByte(void) {
    if (!displayDetected) {
        return (uint16_t)-1;
    }

    uint8_t rx_data[6];
    uint32_t timeout = millis();
    uint16_t out;

    while (genieGetByteCount() < 2) {
        delayedCycles = millis();
        displayDetectTimer = millis();

        if ((millis() - timeout) >= 2000) {
            displayDetectTimer = millis();
            displayDetected = false;

            while (genieGetByteCount() > 0) {
                (void)genieGetByte();
            }
            rx_data[0] = GENIE_PING;
            rx_data[1] = GENIE_DISCONNECTED;
            rx_data[2] = 0;
            rx_data[3] = 0;
            rx_data[4] = 0;
            rx_data[5] = 0;

            if (UserDebuggerHandler != 0) {
                UserDebuggerHandler("Display was disconnected while waiting for next two bytes\r\n");
            }
            genieEnqueueEvent(rx_data);
            return (uint16_t)-1;
        }
    }

    delayedCycles = millis();
    displayDetectTimer = millis();

    out = ((uint16_t)genieGetByte() << 8);
    out |= (uint16_t)genieGetByte();
    return out;
}

// --------------------------------------------------------------------
// Private Function
// --------------------------------------------------------------------
uint8_t genieEnqueueEvent(uint8_t * data) {
    if (EventQueue.n_events < (MAX_GENIE_EVENTS - 2)) {
        bool fnd = false;
        int i, j = EventQueue.wr_index;

        // Check if same cmd/object/index already in queue => update data only
        for (i = EventQueue.n_events; i > 0; i--) {
            j--;
            if (j < 0) {
                j = MAX_GENIE_EVENTS - 1;
            }
            if ((EventQueue.frames[j].reportObject.cmd    == data[0]) &&
                (EventQueue.frames[j].reportObject.object == data[1]) &&
                (EventQueue.frames[j].reportObject.index  == data[2])) {
                EventQueue.frames[j].reportObject.data_msb = data[3];
                EventQueue.frames[j].reportObject.data_lsb = data[4];
                fnd = true;
                break;
            }
        }

        // If not found, add a new event
        if (!fnd) {
            memcpy(&EventQueue.frames[EventQueue.wr_index], data, GENIE_FRAME_SIZE);
            EventQueue.wr_index++;
            EventQueue.wr_index &= (uint8_t)(MAX_GENIE_EVENTS - 1);
            EventQueue.n_events++;
        }
        return (uint8_t)(fnd ? 1 : 0);
    }
    return false;
}
