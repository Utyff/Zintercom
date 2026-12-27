#include "AF.h"
#include "OSAL.h"
#include "OSAL_Clock.h"
#include "OSAL_PwrMgr.h"
#include "ZComDef.h"
#include "ZDApp.h"

#include "zcl.h"
#include "zcl_app.h"
#include "zcl_general.h"

#include "OnBoard.h"
#include "bdb.h"
#include "bdb_interface.h"

#include "hal_led.h"

#include "Debug.h"
#include "battery.h"
#include "factory_reset.h"
#include "hal_key.h"
#include "utils.h"

/*********************************************************************
 * MACROS
 */
#define STATE_NOT_SET 255
#define MODE_NOT_SET 255
/*********************************************************************
 * CONSTANTS
 */

/*********************************************************************
 * TYPEDEFS
 */

/*********************************************************************
 * GLOBAL VARIABLES
 */
static byte zclApp_TaskID;
static byte btnProcessState; // zclApp_State.State when button pressed
static byte bellStartMode;   // zclApp_Config.ModeOpen when bell start

#if defined(ZIC_BATTERY_MODE)
// Timeout before go to sleep.
#define KEEP_WORK_TIME 5000
#endif

// Delay between manual answer (ANSWER_PIN = 1) and door opening
// (ANSWER_PIN = 0, line break) in ms
#define MANUAL_OPEN_DELAY 300

// for Old LED
static byte showMode = false;
static byte showSound = false;

#if defined(ZIC_BATTERY_MODE)
// set when the device goes to sleep (APP_GOTO_SLEEP_EVT in Idle),
// cleared by the first short click that only shows the current mode
static bool asleep = false;
#endif

/*********************************************************************
 * GLOBAL FUNCTIONS
 */

/*********************************************************************
 * LOCAL VARIABLES
 */

/*********************************************************************
 * LOCAL FUNCTIONS
 */

static void zclApp_BasicResetCB(void);
static void zclApp_RestoreAttributesFromNV(void);
static void zclApp_SaveAttributesToNV(void);
static void zclApp_HandleKeys(byte portAndAction, byte keyCode);
static void zclApp_ControlPinsInit(void);
static ZStatus_t zclApp_ReadWriteAuthCB(afAddrType_t *srcAddr, zclAttrRec_t *pAttr, uint8 oper);

static void zclApp_ApplySmartSleep(void);

static void zclApp_OneReport(void);
static void zclApp_ConfigInit(bool restart);

static void zclApp_BtnClicks(byte count);
static void zclApp_BellStarted(void);
static bool zclApp_CheckModeChangeDuringBell(void);
static void zclApp_DoTalk(void);
static void zclApp_ManualAnswer(void);
static void zclApp_TalkStart(void);
static void zclApp_OpenDoor(void);
static void zclApp_RingEnd(void);
static void zclApp_RingDrop(void);
static void zclApp_WorkWithLEDs(void);
#if defined(ZIC_BATTERY_MODE)
static void zclApp_KeepWork(void);
#endif

/*********************************************************************
 * ZCL General Profile Callback table
 */
static zclGeneral_AppCallbacks_t zclApp_CmdCallbacks = {
    zclApp_BasicResetCB, // Basic Cluster Reset command
    NULL,                // Identify Trigger Effect command
    NULL,                // On/Off cluster commands
    NULL,                // On/Off cluster enhanced command Off with Effect
    NULL,                // On/Off cluster enhanced command On with Recall Global Scene
    NULL,                // On/Off cluster enhanced command On with Timed Off
    NULL,                // RSSI Location command
    NULL                 // RSSI Location Response command
};

/**
 * ZCL application initialization.
 * Restores attributes from NV, registers the simple descriptor,
 * ZCL command callbacks, attribute list and read/write authorization callback.
 * Registers for key events, initializes configuration, control pins
 * and periodic attribute reporting timer.
 * @param task_id - OSAL task id of this application
 */
void zclApp_Init(byte task_id) {
    btnProcessState = STATE_NOT_SET;
    bellStartMode = MODE_NOT_SET;

    zclApp_RestoreAttributesFromNV();

    zclApp_TaskID = task_id;

    bdb_RegisterSimpleDescriptor(&zclApp_FirstEP);

    zclGeneral_RegisterCmdCallbacks(zclApp_FirstEP.EndPoint, &zclApp_CmdCallbacks);

    zcl_registerAttrList(zclApp_FirstEP.EndPoint, zclApp_AttrsCount, zclApp_AttrsFirstEP);

    zcl_registerReadWriteCB(zclApp_FirstEP.EndPoint, NULL, zclApp_ReadWriteAuthCB);
    zcl_registerForMsg(zclApp_TaskID);
    RegisterForKeys(zclApp_TaskID);

    LREP("Build %s\r\n", zclApp_DateCodeNT);

    zclApp_ConfigInit(TIMER_START);

    zclApp_ControlPinsInit();

    IO_IMODE_PORT_PIN(0, 0, IO_TRI);

    // apply Smart sleep poll rate after restore from NV
    zclApp_ApplySmartSleep();

#if defined(ZIC_BATTERY_MODE)
    ZMacSetTransmitPower(TX_PWR_PLUS_4); // set 4dBm
    zclApp_KeepWork();
#endif
}

/**
 * Initialize control pins for intercom:
 * CATCH, ANSWER and HANDSET pins set as outputs,
 * P0_0 (income ring detect pin) set as input.
 */
static void zclApp_ControlPinsInit(void) {
    CATCH_SSR &= ~CATCH_BV; // Set PIN as general I/O port functions
    CATCH_DDR |= CATCH_BV;  // Set the port transmission mode for PIN to output

    ANSWER_SSR &= ~ANSWER_BV;
    ANSWER_DDR |= ANSWER_BV;

    HANDSET_SSR &= ~HANDSET_BV;
    HANDSET_DDR |= HANDSET_BV;

    P0SEL &= ~0x01; // Set P0_0 as general I/O port function
    P0DIR &= ~0x01; // Set the port transmission mode of P0_0 to input
    // ? P0INP &= ~0x01;         //Set the port input mode of P0_0 to: pull up/down
}

/**
 * Extends operating time for KEEP_WORK_TIME.
 * After KEEP_WORK_TIME - go to sleep.
 */
#if defined(ZIC_BATTERY_MODE)
static void zclApp_KeepWork(void) {
    osal_pwrmgr_task_state(zclApp_TaskID, PWRMGR_HOLD);
    osal_stop_timerEx(zclApp_TaskID, APP_GOTO_SLEEP_EVT);
    osal_clear_event(zclApp_TaskID, APP_GOTO_SLEEP_EVT);
    osal_start_timerEx(zclApp_TaskID, APP_GOTO_SLEEP_EVT, KEEP_WORK_TIME);
}
#endif

/**
 * Apply Smart sleep mode (zclApp_Config.Smart) to the end device poll rate.
 * Smart sleep ON  - the device periodically polls the parent
 *                    (SMART_SLEEP_POLL_RATE ms) and checks for pending
 *                    messages; commands from z2m arrive with a small delay.
 * Smart sleep OFF - poll rate 0 (deep sleep, see doc/sleep_work_modes.md):
 *                    messages are buffered by the parent router and delivered
 *                    on the next wake-up (button press / incoming ring).
 */
static void zclApp_ApplySmartSleep(void) {
#if defined(ZIC_BATTERY_MODE)
    if (zclApp_Config.Smart) {
        NLME_SetPollRate(SMART_SLEEP_POLL_RATE);
    } else {
        NLME_SetPollRate(0);
    }
    LREP("Smart sleep %d, poll rate applied\r\n", zclApp_Config.Smart);
#endif
}

/**
 * ZCL application OSAL event loop.
 * Handles system messages: KEY_CHANGE (keys) and ZCL_INCOMING_MSG.
 * Handles application events.
 * @param task_id - OSAL task id
 * @param events - bit-map of pending events
 * @return unprocessed events bit-map
 */
uint16 zclApp_event_loop(uint8 task_id, uint16 events) {
    LREP("%ld events 0x%x %d %d\r\n", osal_getClock(), events, zclApp_State.State, zclApp_Config.Smart);
    if (events & SYS_EVENT_MSG) {
        afIncomingMSGPacket_t *MSGpkt;
        while ((MSGpkt = (afIncomingMSGPacket_t *)osal_msg_receive(zclApp_TaskID))) {
            LREP("MSGpkt->hdr.event 0x%X clusterId=0x%X\r\n", MSGpkt->hdr.event, MSGpkt->clusterId);
            switch (MSGpkt->hdr.event) {
            case KEY_CHANGE:
                zclApp_HandleKeys(((keyChange_t *)MSGpkt)->state, ((keyChange_t *)MSGpkt)->keys);
                break;

            case ZCL_INCOMING_MSG:
                if (((zclIncomingMsg_t *)MSGpkt)->attrCmd) {
                    osal_mem_free(((zclIncomingMsg_t *)MSGpkt)->attrCmd);
                }
                break;

            case ZDO_STATE_CHANGE:
#if defined(ZIC_BATTERY_MODE)
                // Network state changed (join / rejoin / parent lost-restored).
                // (APP_COMMISSIONING_CLOCK_DOWN_POLING_RATE_EVT -> zclCommissioning_Sleep)
                // will reset the poll rate to 0 10 s after connect, need to fix it
                if ((devStates_t)MSGpkt->hdr.status == DEV_END_DEVICE) {
                    zclApp_ApplySmartSleep();
                    osal_start_timerEx(zclApp_TaskID, APP_SMART_SLEEP_EVT, 15000);
                }
#endif
                break;

            default:
                break;
            }

            // Release the memory
            osal_msg_deallocate((uint8 *)MSGpkt);
        }
        // return unprocessed events
        return events ^ SYS_EVENT_MSG;
    }
    if (events & APP_REPORT_EVT) {
        zclApp_OneReport();
        return events ^ APP_REPORT_EVT;
    }

    if (events & APP_SAVE_ATTRS_EVT) {
        zclApp_SaveAttributesToNV();
        zclApp_ApplySmartSleep();
        zclApp_ConfigInit(TIMER_RESTART);
        return events ^ APP_SAVE_ATTRS_EVT;
    }

#if defined(ZIC_BATTERY_MODE)
    if (events & APP_SMART_SLEEP_EVT) {
        zclApp_ApplySmartSleep();
        return events ^ APP_SMART_SLEEP_EVT;
    }
#endif

    if (events & APP_BELL_STOP_EVT) {
        zclApp_RingEnd();
        return events ^ APP_BELL_STOP_EVT;
    }

    if (events & APP_TALK_START_EVT) {
        zclApp_TalkStart();
        return events ^ APP_TALK_START_EVT;
    }

    if (events & APP_OPEN_DOOR_EVT) {
        zclApp_OpenDoor();
        return events ^ APP_OPEN_DOOR_EVT;
    }

    if (events & APP_RING_END_EVT) {
        zclApp_RingEnd();
        return events ^ APP_RING_END_EVT;
    }

    if (events & APP_WORK_LED_EVT) {
        zclApp_WorkWithLEDs();
        return events ^ APP_WORK_LED_EVT;
    }

    if (events & APP_BTN_CLICK_EVT) {
        zclApp_BtnClicks(1);
        return events ^ APP_BTN_CLICK_EVT;
    }

    if (events & APP_BTN_DOUBLE_EVT) {
        zclApp_BtnClicks(2);
        return events ^ APP_BTN_DOUBLE_EVT;
    }

    if (events & APP_BTN_HOLD_EVT) {
        zclApp_BtnClicks(255);
        return events ^ APP_BTN_HOLD_EVT;
    }

#if defined(ZIC_BATTERY_MODE)
    if (events & APP_GOTO_SLEEP_EVT) {
        if (zclApp_State.State == Idle) {
            HalLedSet(HAL_LED_ALL, HAL_LED_MODE_OFF);
            asleep = true; // mark device as asleep for track wakeup by button
            osal_pwrmgr_task_state(zclApp_TaskID, PWRMGR_CONSERVE);
        } else {
            osal_start_timerEx(zclApp_TaskID, APP_GOTO_SLEEP_EVT, KEEP_WORK_TIME);
        }
        return events ^ APP_GOTO_SLEEP_EVT;
    }
#endif

    return 0;
}

/**
 * Called when a KEY_CHANGE event is received.
 * Handle Income ring pin and Button pin.
 * Start Ring-state sequence
 * Generates events: APP_BTN_CLICK_EVT, APP_BTN_DOUBLE_EVT
 * Start timer for event APP_BTN_HOLD_EVT
 * @param portAndAction - bit-map: 2 bits PRESS/RELEASE and 3 bits IO-ports[0-2]
 * @param keyCode - pins bit-map
 */
static void zclApp_HandleKeys(byte portAndAction, byte keyCode) {
#if defined(ZIC_BATTERY_MODE)
    // start keep work timeout
    zclApp_KeepWork();
#endif

    if (portAndAction & KEY_INCOME_PORT && keyCode & KEY_INCOME_PIN) { // Income ring pin P0_0
#if defined(ZIC_BATTERY_MODE)
        asleep = false; // reset flag for "first click in sleep"
#endif
        if (portAndAction & HAL_KEY_PRESS) {
            zclApp_BellStarted();
        } else {
            // In case (portAndAction & HAL_KEY_RELEASE)
            LREPMaster((uint8 *)"Income ring release\r\n");
        }
    }

    if (portAndAction & KEY1_PORT && keyCode & KEY1_PIN) { // Button pin P2_0
        zclFactoryResetter_HandleKeys(portAndAction, keyCode);
        if (portAndAction & HAL_KEY_PRESS) {
            if (btnProcessState == STATE_NOT_SET) {
                // remember the state for process button hold
                btnProcessState = zclApp_State.State;
            }
            LREP("%ld Key pressed. Clicks - %d\r\n", osal_getClock(), zclApp_State.clicks);
            if (zclApp_State.clicks < 2) {
                zclApp_State.clicks++;
            }

            osal_start_timerEx(zclApp_TaskID, APP_BTN_HOLD_EVT, BTN_HOLD_TIME);
            osal_stop_timerEx(zclApp_TaskID, APP_BTN_CLICK_EVT);
        }
        if (portAndAction & HAL_KEY_RELEASE) {
            LREP("%ld Key released\r\n", osal_getClock());

            osal_stop_timerEx(zclApp_TaskID, APP_BTN_HOLD_EVT);
            if (zclApp_State.clicks == 1) {
                osal_start_timerEx(zclApp_TaskID, APP_BTN_CLICK_EVT, BTN_DBL_CLICK_TIME); // 250 ms - double click timeout
            }
            if (zclApp_State.clicks == 2) {
                osal_start_timerEx(zclApp_TaskID, APP_BTN_DOUBLE_EVT, 50);
            }
        }
    }
}

/**
 * Button click logic.
 * 1 click: In Idle state - change mode: Never>Once>Always>Drop
 *          In Ring state - manual answer: open door by the current call
 *          Battery mode: the first short click after wake-up from sleep
 *          only shows the current mode (LED) and does not change it
 * Double click: In Idle state - change sound mode
 * Long click: In Idle state - reset mode to Never & Sound On
 *             Other state - drop ring
 * @param count 1 - one click, 2 - double click, 255 - long click
 */
static void zclApp_BtnClicks(byte count) {
    zclApp_State.clicks = 0;
    osal_start_timerEx(zclApp_TaskID, APP_WORK_LED_EVT, 50);

    switch (count) {
    case 1:
        if (zclApp_State.State == Idle) {
#if defined(ZIC_BATTERY_MODE)
            // first short click after wake-up from sleep - don't change mode,
            // only show the current mode via LED
            if (asleep) {
                asleep = false;
                LREP("Wake-up click. Mode %d\r\n", zclApp_Config.ModeOpen);
            } else
#endif
            {
                // if we don't have income ring - change mode
                if (zclApp_Config.ModeOpen < Drop) {
                    zclApp_Config.ModeOpen++;
                } else {
                    zclApp_Config.ModeOpen = Never;
                }
                zclApp_OneReport();
            }
        } else if (zclApp_State.State == Ring) {
            // manual answer: open the door by the current ring call
            zclApp_ManualAnswer();
        }
        LREP("Click. Mode %d, state %d\r\n", zclApp_Config.ModeOpen, zclApp_State.State);
        showMode = true;
        break;
    case 2:
        LREP("Btn dbl. State %d. SndMode %d\r\n", zclApp_State.State, zclApp_Config.ModeSound);
        if (zclApp_State.State == Idle) {
            // change Sound mode
            zclApp_Config.ModeSound = !zclApp_Config.ModeSound;
            HANDSET_PIN = !zclApp_Config.ModeSound;
            CATCH_PIN = !zclApp_Config.ModeSound;
            zclApp_OneReport();
        }
        showSound = true;
        break;
    case 255:
        LREP("Btn hold. State %d\r\n", zclApp_State.State);
        if (btnProcessState == Idle && zclApp_State.State == Idle) {
            // if we don't have income ring - reset mode
            zclApp_Config.ModeOpen = Never;
            zclApp_Config.ModeSound = SOUND_ENABLED;
            HANDSET_PIN = 0;
            CATCH_PIN = 0;
            zclApp_OneReport();
        } else if (btnProcessState == Ring && zclApp_State.State == Ring) {
            // if we have income ring - drop the current call
            zclApp_RingDrop();
        }
        showMode = true;
        showSound = true;
        break;
    default:
        break;
    }
    btnProcessState = STATE_NOT_SET;
}

/**
 * Called when bell start.
 * Start timer for start talk phase.
 * All modes run the Ring stage: state = Ring + binding OnOff On command.
 * Never mode stops here - no Talk phase, no door opening.
 * On the first bell remembers ModeOpen into bellStartMode.
 * If the mode was changed from Never to Once/Always via Zigbee
 * during the call (state Ring) - opens the door as on a short click.
 */
static void zclApp_BellStarted(void) {
    LREPMaster((uint8 *)"Bell start\r\n");

    if (zclApp_State.State == Idle) {
        // new ring start - remember the mode at the bell start
        bellStartMode = zclApp_Config.ModeOpen;
        // start delay before - talk > open|drop
        // (Never mode has no Talk phase - no door opening)
        if (zclApp_Config.ModeOpen != Never) {
            osal_start_timerEx(zclApp_TaskID, APP_TALK_START_EVT, zclApp_Config.TimeRing * 1000);
        }

        // send Zigbee binding command
        afAddrType_t indirect_DstAddr = {.addrMode = (afAddrMode_t)AddrNotPresent, .endPoint = 0, .addr.shortAddr = 0};
        zclGeneral_SendOnOff_CmdOn(zclApp_FirstEP.EndPoint, &indirect_DstAddr, FALSE, bdb_getZCLFrameCounter());

        // set status Ring
        zclApp_State.State = Ring;
        zclApp_OneReport();
    }
    // check mode change via Zigbee during the call (only in Ring state)
    zclApp_CheckModeChangeDuringBell();
    // Blink RED LED
    osal_start_timerEx(zclApp_TaskID, APP_WORK_LED_EVT, 50); // change LEDs

    if (zclApp_State.State == Idle || zclApp_State.State == Ring) {
        // Every incoming call retains the status Ring.
        osal_stop_timerEx(zclApp_TaskID, APP_BELL_STOP_EVT);
        osal_start_timerEx(zclApp_TaskID, APP_BELL_STOP_EVT, zclApp_Config.TimeBell * 1000);
    }
}

/**
 * Check ModeOpen change during the call via Zigbee.
 * The door is opened only if:
 * - the call started in Never mode (bellStartMode == Never);
 * - ModeOpen was changed to Once or Always;
 * - the current state is Ring (changes in Talk/Open are ignored,
 *   the current Ring cycle is not changed).
 * The door is opened as on a short button click - zclApp_ManualAnswer().
 * @return true if the door was opened (the Ring scenario continues
 *         via ManualAnswer)
 */
static bool zclApp_CheckModeChangeDuringBell(void) {
    if (zclApp_State.State == Ring && bellStartMode == Never && (zclApp_Config.ModeOpen == Once || zclApp_Config.ModeOpen == Always)) {
        LREPMaster((uint8 *)"Mode changed Never>Once/Always - open door\r\n");
        zclApp_ManualAnswer();
        return true;
    }
    return false;
}

/**
 * Enter Talk stage: answer the line (ANSWER_PIN = 1), disconnect
 * the handset or its imitator by ModeSound, set State = Talk and
 * report. Also stops pending APP_TALK_START_EVT / APP_BELL_STOP_EVT
 * (pending wait and bell guard are not needed in Talk stage).
 * Used by zclApp_TalkStart, zclApp_ManualAnswer, zclApp_RingDrop.
 */
static void zclApp_DoTalk(void) {
    // we answer now - pending talk wait and bell guard are not needed
    osal_stop_timerEx(zclApp_TaskID, APP_TALK_START_EVT);
    osal_stop_timerEx(zclApp_TaskID, APP_BELL_STOP_EVT);

    // Connect Handset-Up imitator to the line (answer)
    ANSWER_PIN = 1;
    // Disconnect the handset or its imitator from the line
    if (zclApp_Config.ModeSound == SOUND_ENABLED) {
        HANDSET_PIN = 1;
    } else {
        CATCH_PIN = 0;
    }
    zclApp_State.State = Talk;
    zclApp_OneReport();
}

/**
 * Manual answer by button click during Ring phase.
 * Immediately answers the line (ANSWER_PIN = 1, as zclApp_TalkStart),
 * then after MANUAL_OPEN_DELAY ms opens the door (ANSWER_PIN = 0,
 * line break) in any ModeOpen mode, including Never.
 * Call scenario finishes via APP_OPEN_DOOR_EVT -> APP_RING_END_EVT.
 */
static void zclApp_ManualAnswer(void) {
    LREPMaster((uint8 *)"Manual answer\r\n");

    zclApp_DoTalk();

    // open the door right away - line break after a short pause
    osal_start_timerEx(zclApp_TaskID, APP_OPEN_DOOR_EVT, MANUAL_OPEN_DELAY);
}

/**
 * Start of talk phase.
 * Connect Handset-Up imitator to the line.
 * Disconnect the handset or its imitator from the line.
 * Sends Zigbee attribute report.
 * Run timer for next step.
 */
static void zclApp_TalkStart(void) {
    zclApp_DoTalk();

    // next step
    if (zclApp_Config.ModeOpen == Once || zclApp_Config.ModeOpen == Always) {
        osal_start_timerEx(zclApp_TaskID, APP_OPEN_DOOR_EVT, zclApp_Config.TimeTalk * 1000);
    } else {
        osal_start_timerEx(zclApp_TaskID, APP_RING_END_EVT, zclApp_Config.TimeTalk * 1000);
    }
}

/**
 * Open door phase.
 * Disconnect Handset-Up imitator and creating a line break.
 * Sends attribute report.
 * Note: this event is scheduled only when door opening is expected
 * (auto - modes Once/Always, or manual answer in any mode),
 * so no additional mode check is needed here.
 */
static void zclApp_OpenDoor(void) {
    // Manual answer opens the door in any mode (incl. Never),
    // auto path reaches here only for Once/Always
    ANSWER_PIN = 0;
    zclApp_State.State = Open;
    zclApp_OneReport();

    // next step
    osal_start_timerEx(zclApp_TaskID, APP_RING_END_EVT, zclApp_Config.TimeOpen * 1000);
}

/**
 * End Ring sequence.
 * Reset control pins.
 * Send Off command to binding endpoints.
 * Set status to Idle, set ModeOpen to Never if it was Once.
 * Send Zigbee report. Run event for update LED.
 */
static void zclApp_RingEnd(void) {
    // If mode changed from Never in state Ring - open the door
    // the scenario continues via ManualAnswer
    if (zclApp_CheckModeChangeDuringBell()) {
        return;
    }

    CATCH_PIN = !zclApp_Config.ModeSound;
    HANDSET_PIN = !zclApp_Config.ModeSound;
    ANSWER_PIN = 0;

    // stop Ring sequence
    osal_stop_timerEx(zclApp_TaskID, APP_TALK_START_EVT);

    afAddrType_t indirect_DstAddr = {.addrMode = (afAddrMode_t)AddrNotPresent, .endPoint = 0, .addr.shortAddr = 0};
    zclGeneral_SendOnOff_CmdOff(zclApp_FirstEP.EndPoint, &indirect_DstAddr, FALSE, bdb_getZCLFrameCounter());

    if (zclApp_Config.ModeOpen == Once) {
        zclApp_Config.ModeOpen = Never;
    }
    // end of the call - reset the mode remembered at the bell start
    bellStartMode = MODE_NOT_SET;
    zclApp_State.State = Idle;
    zclApp_OneReport();
    osal_start_timerEx(zclApp_TaskID, APP_WORK_LED_EVT, 50); // change LEDs
}

/**
 * Drop the current call by long button press (any state != Idle:
 * Ring, Talk or Open).
 * Stops all pending ring-sequence timers.
 * In Ring state - goes through the Talk stage (answers the line,
 * ANSWER_PIN = 1) and ends the call after TimeTalk seconds without
 * door opening - the same scenario as Drop mode: Ring -> Talk -> RingEnd.
 * In Talk/Open state - ends the call immediately via zclApp_RingEnd().
 */
static void zclApp_RingDrop(void) {
    LREPMaster((uint8 *)"Ring drop\r\n");

    // stop the whole ring sequence timers
    osal_stop_timerEx(zclApp_TaskID, APP_TALK_START_EVT);
    osal_stop_timerEx(zclApp_TaskID, APP_OPEN_DOOR_EVT);
    osal_stop_timerEx(zclApp_TaskID, APP_RING_END_EVT);
    osal_stop_timerEx(zclApp_TaskID, APP_BELL_STOP_EVT);

    if (zclApp_State.State == Ring) {
        // go through the Talk stage - answer the line (as in Drop mode)
        zclApp_DoTalk();

        // end the call after TimeTalk, without door opening
        osal_start_timerEx(zclApp_TaskID, APP_RING_END_EVT, zclApp_Config.TimeTalk * 1000);
    } else {
        // already in Talk/Open - finish the call
        zclApp_RingEnd();
    }
}

/**
 * LED update.
 * Also controls old single LED (shows Mode/Sound changes via blink),
 * and RGB LEDs: GREEN - mode Always and Once, RED - mode Drop or active call,
 * BLUE - sound is off.
 */
static void zclApp_WorkWithLEDs(void) {
    LREPMaster((uint8 *)"LED\r\n");
#if defined(ZIC_BATTERY_MODE)
    zclApp_KeepWork(); // keep work after: key press, bell start, zigbee cmd
#endif

    // old version led
    if (showSound & showMode) {
        // reset mode - On for 2 sec
        showSound = false;
        showMode = false;
        HalLedBlink(OLD_LED, 1, 99, 2000);
    } else if (showSound) {
        // show Sound mode - slow blink 1 or 2 times
        showSound = false;
        HalLedBlink(OLD_LED, zclApp_Config.ModeSound + 1, 50, 750);
    } else if (showMode) {
        // show Mode - fast blink 1-4 times
        showMode = false;
        HalLedBlink(OLD_LED, zclApp_Config.ModeOpen + 1, 50, 250);
    }

    // new version LED
    if (zclApp_Config.ModeOpen == Always) {
        HalLedSet(GREEN_LED, HAL_LED_MODE_ON);
    }
    if (zclApp_Config.ModeOpen != Always) {
        HalLedSet(GREEN_LED, HAL_LED_MODE_OFF);
    }
    if (zclApp_Config.ModeOpen == Once) {
        HalLedBlink(GREEN_LED, 0, 95, 500);
    }
    if (zclApp_Config.ModeOpen == Drop) {
        HalLedSet(RED_LED, HAL_LED_MODE_ON);
    }
    if (zclApp_Config.ModeOpen != Drop) {
        HalLedSet(RED_LED, HAL_LED_MODE_OFF);
    }
    if (zclApp_State.State != Idle) {
        // HalLedSet(RED_LED, HAL_LED_MODE_BLINK);
        HalLedBlink(RED_LED, 2, 50, 500);
    }
    if (zclApp_Config.ModeSound != SOUND_DISABLED) {
        HalLedSet(BLUE_LED, HAL_LED_MODE_OFF);
    } else {
        HalLedSet(BLUE_LED, HAL_LED_MODE_ON);
    }
}

/**
 * Send report of all reportable intercom attributes:
 * STATE, MODEOPEN, MODESOUND.
 * 1 call bdb_RepChangedAttrValue report all reportable attributes in cluster
 */
static void zclApp_OneReport(void) {
#if defined(ZIC_BATTERY_MODE)
    zclBattery_Report();
#endif
    bdb_RepChangedAttrValue(zclApp_FirstEP.EndPoint, ZCL_INTERCOM, ATTRID_STATE);
}

/**
 * ZCL Callbacks function
 * Basic cluster reset command handler.
 * Resets attributes to default values and saves them to NV.
 */
static void zclApp_BasicResetCB(void) {
    LREPMaster((uint8 *)"BasicResetCB\r\n");
    zclApp_ResetAttributesToDefaultValues();
    zclApp_SaveAttributesToNV();
}

/**
 * ZCL read/write authorization callback.
 * Called on any attribute read/write from remote device.
 * Schedules attributes save to NV (APP_SAVE_ATTRS_EVT) with small delay
 * to batch multiple attribute writes.
 * @param srcAddr - source address of the request
 * @param pAttr - attribute record being accessed
 * @param oper - operation (ZCL_READ_ATTR / ZCL_WRITE_ATTR)
 * @return ZSuccess - access allowed
 */
static ZStatus_t zclApp_ReadWriteAuthCB(afAddrType_t *srcAddr, zclAttrRec_t *pAttr, uint8 oper) {
    LREPMaster((uint8 *)"AUTH CB called\r\n");
    osal_start_timerEx(zclApp_TaskID, APP_SAVE_ATTRS_EVT, 200);
#if defined(ZIC_BATTERY_MODE)
    zclBattery_Report();
#endif
    return ZSuccess;
}

/**
 * Save application configuration (zclApp_Config) to NV memory
 * (item NW_APP_CONFIG).
 */
static void zclApp_SaveAttributesToNV(void) {
    uint8 writeStatus = osal_nv_write(NW_APP_CONFIG, 0, sizeof(application_config_t), &zclApp_Config);
    LREP("%ld Saving attributes to NV write=%d\r\n", osal_getClock(), writeStatus);
}

/**
 * Initialize configuration-dependent timers and pins.
 * (Re)starts the periodic attribute report timer with interval
 * TimeReport minutes and updates LEDs.
 * In Idle state applies ModeSound to HANDSET/CATCH pins and
 * releases ANSWER pin.
 * @param restart - if true, stop pending report timer before restart
 */
static void zclApp_ConfigInit(bool restart) {
    if (restart) {
        LREPMaster((uint8 *)"Stop report event timer\r\n");
        osal_stop_timerEx(zclApp_TaskID, APP_REPORT_EVT);
        osal_clear_event(zclApp_TaskID, APP_REPORT_EVT);
    }
    uint32 ReportInterval = (uint32)zclApp_Config.TimeReport * (uint32)60;
    LREP("%ld Start report interval %d sec\r\n", osal_getClock(), ReportInterval);
    osal_start_reload_timer(zclApp_TaskID, APP_REPORT_EVT, ReportInterval * (uint32)1000);
    osal_start_timerEx(zclApp_TaskID, APP_WORK_LED_EVT, 50);

    // set control-pins
    if (zclApp_State.State == Idle) {
        HANDSET_PIN = !zclApp_Config.ModeSound;
        CATCH_PIN = !zclApp_Config.ModeSound;
        ANSWER_PIN = 0;
    }

    // attributes may have been changed via Zigbee during the call -
    // if ModeOpen was changed from Never to Once/Always, open the door
    zclApp_CheckModeChangeDuringBell();
}

/**
 * Restore application configuration from NV memory (item NW_APP_CONFIG).
 * If NV item is uninitialized, writes current defaults to NV first.
 */
static void zclApp_RestoreAttributesFromNV(void) {
    uint8 status = osal_nv_item_init(NW_APP_CONFIG, sizeof(application_config_t), NULL);
    LREP("Restoring attributes from NV  status=%d \r\n", status);
    if (status == NV_ITEM_UNINIT) {
        uint8 writeStatus = osal_nv_write(NW_APP_CONFIG, 0, sizeof(application_config_t), &zclApp_Config);
        LREP("NV was empty, writing %d\r\n", writeStatus);
    }
    if (status == ZSUCCESS) {
        LREPMaster((uint8 *)"Reading from NV\r\n");
        osal_nv_read(NW_APP_CONFIG, 0, sizeof(application_config_t), &zclApp_Config);
    }
}
