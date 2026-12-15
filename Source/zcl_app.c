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

#if defined(ZIC_BATTERY_MODE)
// Timeout before go to sleep.
// TODO Must be bigger than - FACTORY_RESET_HOLD_TIME_LONG
#define KEEP_WORK_TIME 5000
#endif

// for Old LED
static byte showMode = false;
static byte showSound = false;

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

static void zclApp_OneReport(void);
static void zclApp_ConfigInit(bool restart);

static void zclApp_BtnClicks(byte count);
static void zclApp_RingRun(void);
static void zclApp_TalkStart(void);
static void zclApp_RingEnd(void);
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
 * Called when a KEY_CHANGE event is received.
 * Start Ring-state sequence
 * Generates events: APP_BTN_CLICK_EVT, APP_BTN_DOUBLE_EVT
 * Start timer for event APP_BTN_HOLD_EVT
 * @param portAndAction - bit-map: 2 bits PRESS/RELEASE and 3 bits IO-ports[0-2]
 * @param keyCode - pins bit-map
 */
static void zclApp_HandleKeys(byte portAndAction, byte keyCode) {
#if defined(ZIC_BATTERY_MODE)
    zclApp_KeepWork();
#endif

    if (portAndAction & KEY_INCOME_PORT) { // Income ring pin P0_0 TODO add check Income pin
        // exit old stop timer
        osal_stop_timerEx(zclApp_TaskID, APP_RING_STOP_EVT);
        osal_start_timerEx(zclApp_TaskID, APP_RING_STOP_EVT, zclApp_Config.TimeBell * 1000);
        if (portAndAction & HAL_KEY_PRESS) {
            // start Ring-state sequence
            if (zclApp_State.State == Idle) {
                LREPMaster((uint8 *)"Ring start\r\n");
                osal_start_timerEx(zclApp_TaskID, APP_RING_RUN_EVT, 50);
                afAddrType_t inderect_DstAddr = {.addrMode = (afAddrMode_t)AddrNotPresent, .endPoint = 0, .addr.shortAddr = 0};
                zclGeneral_SendOnOff_CmdOn(zclApp_FirstEP.EndPoint, &inderect_DstAddr, FALSE, bdb_getZCLFrameCounter());
            }
        }
    }

    if (portAndAction & KEY1_PORT) { // Button pin P2_0  TODO add check BUTTON pin
        zclFactoryResetter_HandleKeys(portAndAction, keyCode);
        if (portAndAction & HAL_KEY_PRESS) {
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
 * ZCL application OSAL event loop.
 * Handles system messages: KEY_CHANGE (keys) and ZCL_INCOMING_MSG.
 * Handles application events.
 * @param task_id - OSAL task id
 * @param events - bit-map of pending events
 * @return unprocessed events bit-map
 */
uint16 zclApp_event_loop(uint8 task_id, uint16 events) {
    LREP("%ld events 0x%x\r\n", osal_getClock(), events);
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
        LREPMaster((uint8 *)"APP_REPORT_EVT\r\n");
        zclApp_OneReport();
        return (events ^ APP_REPORT_EVT);
    }

    if (events & APP_SAVE_ATTRS_EVT) {
        LREPMaster((uint8 *)"APP_SAVE_ATTRS_EVT\r\n");
        zclApp_SaveAttributesToNV();
        zclApp_ConfigInit(TIMER_RESTART);
        return (events ^ APP_SAVE_ATTRS_EVT);
    }

    if (events & APP_RING_RUN_EVT) {
        LREPMaster((uint8 *)"APP_RING_RUN_EVT\r\n");
        zclApp_RingRun();
        return (events ^ APP_RING_RUN_EVT);
    }

    if (events & APP_RING_STOP_EVT) {
        LREP("APP_RING_STOP_EVT Stat %d\r\n", zclApp_State.State);
        // if answer started - break not allowed
        if (zclApp_State.State == Ring) {
            zclApp_RingEnd();
        }
        return (events ^ APP_RING_STOP_EVT);
    }

    if (events & APP_TALK_START_EVT) {
        LREPMaster((uint8 *)"APP_TALK_START_EVT\r\n");
        zclApp_TalkStart();
        return (events ^ APP_TALK_START_EVT);
    }

    if (events & APP_WORK_LED_EVT) {
        LREPMaster((uint8 *)"APP_WORK_LED_EVT\r\n");
        zclApp_WorkWithLEDs();
        return (events ^ APP_WORK_LED_EVT);
    }

    if (events & APP_BTN_CLICK_EVT) {
        LREPMaster((uint8 *)"APP_BTN_CLICK_EVT\r\n");
        zclApp_BtnClicks(1);
        return (events ^ APP_BTN_CLICK_EVT);
    }

    if (events & APP_BTN_DOUBLE_EVT) {
        LREPMaster((uint8 *)"APP_BTN_DOUBLE_EVT\r\n");
        zclApp_BtnClicks(2);
        return (events ^ APP_BTN_DOUBLE_EVT);
    }

    if (events & APP_BTN_HOLD_EVT) {
        LREPMaster((uint8 *)"APP_BTN_HOLD_EVT\r\n");
        zclApp_BtnClicks(255);
        return (events ^ APP_BTN_HOLD_EVT);
    }

#if defined(ZIC_BATTERY_MODE)
    if (events & APP_GOTO_SLEEP_EVT) {
        LREPMaster((uint8 *)"APP_GOTO_SLEEP_EVT\r\n");
        if (zclApp_State.State == Idle) {
            HalLedSet(HAL_LED_ALL, HAL_LED_MODE_OFF);
            osal_pwrmgr_task_state(zclApp_TaskID, PWRMGR_CONSERVE);
        } else {
            osal_start_timerEx(zclApp_TaskID, APP_GOTO_SLEEP_EVT, KEEP_WORK_TIME);
        }
        return (events ^ APP_GOTO_SLEEP_EVT);
    }
#endif

    return 0;
}

/**
 * One step of the Ring-state sequence: Idle > Ring > Talk > Open > Dropped.
 * Depending on ModeOpen (Never/Once/Always/Drop) walks through the states,
 * schedules the next step via APP_RING_RUN_EVT timer and updates LEDs.
 * Never: stay on Ring until timeout; Once/Always: open door after talk;
 * Drop: skip "open" and end call directly.
 */
static void zclApp_RingRun(void) {
    LREP("%ld Ring state %d\r\n", osal_getClock(), zclApp_State.State);
    // timeout for next ring step
    // 250 - default ring timeout in Never mode
    uint32 timeout_value = 250;

    switch (zclApp_State.State) {
    case Idle:
        zclApp_State.State = Ring;
        if (zclApp_Config.ModeOpen != Never) {
            timeout_value = zclApp_Config.TimeRing * 1000;
        }
        zclApp_OneReport();
        break;
    case Ring:
        if (zclApp_Config.ModeOpen == Never) {
            break; // in mode Never - stay on the ring
        }
        zclApp_State.State = Talk;
        timeout_value = zclApp_Config.TimeTalk * 1000;
        zclApp_TalkStart();
        break;
    case Talk:
        osal_stop_timerEx(zclApp_TaskID, APP_RING_STOP_EVT);
        if (zclApp_Config.ModeOpen == Once || zclApp_Config.ModeOpen == Always) {
            // open door
            timeout_value = zclApp_Config.TimeOpen * 1000;
            zclApp_State.State = Open;
            ANSWER_PIN = 0;
            zclApp_OneReport();
            break;
        }
        // in mode Drop > Don't break here. End call without open
    case Open:
        // end call
        osal_stop_timerEx(zclApp_TaskID, APP_RING_STOP_EVT);
        zclApp_RingEnd();
        timeout_value = 0;
        break;
    default:
        break;
    }

    if (timeout_value != 0) {
        osal_start_timerEx(zclApp_TaskID, APP_RING_RUN_EVT, timeout_value);
    }
    osal_start_timerEx(zclApp_TaskID, APP_WORK_LED_EVT, 50);
}

/**
 * Start of talk phase.
 * Raises ANSWER pin (handsfree/line relay), switches HANDSET or CATCH pin
 * depending on ModeSound, sends attribute report.
 */
static void zclApp_TalkStart(void) {
    LREPMaster((uint8 *)"Talk start\r\n");
    zclApp_OneReport();
    ANSWER_PIN = 1;
    if (zclApp_Config.ModeSound == true) {
        HANDSET_PIN = 1;
    } else {
        CATCH_PIN = 0;
    }
}

/**
 * Reset Ring sequence.
 * Set status to Idle, reset control pins, stop ring timers,
 * send Off command to binding endpoints,
 * reset ModeOpen to Never if it was Once.
 * Send Zigbee report.
 */
static void zclApp_RingEnd(void) {
    LREPMaster((uint8 *)"Ring end\r\n");
    CATCH_PIN = !zclApp_Config.ModeSound;
    HANDSET_PIN = !zclApp_Config.ModeSound;
    ANSWER_PIN = 0;
    osal_stop_timerEx(zclApp_TaskID, APP_RING_RUN_EVT);
    osal_start_timerEx(zclApp_TaskID, APP_WORK_LED_EVT, 50); // change LEDs
    zclApp_State.State = Idle;

    afAddrType_t inderect_DstAddr = {.addrMode = (afAddrMode_t)AddrNotPresent, .endPoint = 0, .addr.shortAddr = 0};
    zclGeneral_SendOnOff_CmdOff(zclApp_FirstEP.EndPoint, &inderect_DstAddr, FALSE, bdb_getZCLFrameCounter());

    if (zclApp_Config.ModeOpen == Once) {
        zclApp_Config.ModeOpen = Never;
    }
    zclApp_OneReport();
}

/**
 * LED update.
 * Also controls old single LED (shows Mode/Sound changes via blink),
 * and RGB LEDs: GREEN - mode Always and Once, RED - mode Drop or active call,
 * BLUE - sound is off.
 */
static void zclApp_WorkWithLEDs(void) {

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
        HalLedSet(RED_LED, HAL_LED_MODE_BLINK);
    }
    // ModeSound: true - sound enabled, false - Sound disabled
    if (zclApp_Config.ModeSound == true) {
        HalLedSet(BLUE_LED, HAL_LED_MODE_OFF);
    } else {
        HalLedSet(BLUE_LED, HAL_LED_MODE_ON);
    }
}

/**
 * Button click logic.
 * 1 click: In Idle state - change mode: Never>Once>Always>Drop
 *          In Ring state and mode Never - open door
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
            // if we don't have income ring - change mode
            if (zclApp_Config.ModeOpen < Drop) {
                zclApp_Config.ModeOpen++;
            } else {
                zclApp_Config.ModeOpen = Never;
            }
            zclApp_OneReport();
        } else {
            // if we have income ring, and mode is Never - open door
            if (zclApp_State.State == Ring && zclApp_Config.ModeOpen == Never) {
                zclApp_Config.ModeOpen = Once;
            }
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
        if (zclApp_State.State == Idle) {
            // if we don't have income ring - reset mode
            // ModeSound: true - sound enabled, false - Sound disabled
            zclApp_Config.ModeSound = true;
            HANDSET_PIN = !zclApp_Config.ModeSound;
            CATCH_PIN = !zclApp_Config.ModeSound;
            zclApp_Config.ModeOpen = Never;
            zclApp_OneReport();
        } else {
            // if we have income ring - drop it
            if (zclApp_State.State == Ring) {
                // in stage "ring" - start talk
                osal_stop_timerEx(zclApp_TaskID, APP_RING_RUN_EVT);
                osal_start_timerEx(zclApp_TaskID, APP_RING_RUN_EVT, zclApp_Config.TimeTalk * 1000);
                zclApp_TalkStart();
            }
            // skip step "open", go to end call
            zclApp_State.State = Open;
            osal_start_timerEx(zclApp_TaskID, APP_RING_STOP_EVT, 250);
        }
        showMode = true;
        showSound = true;
        break;
    default:
        break;
    }
}

/**
 * Send report of changed intercom attributes:
 * STATE, MODEOPEN, MODESOUND.
 * TODO - Zintercom sends 3 reports simultaneously. A single call to bdb_RepChangedAttrValue() may be required.
 */
static void zclApp_OneReport(void) {
    // #if defined(ZIC_BATTERY_MODE)
    //     zclBattery_Report();
    // #endif
    bdb_RepChangedAttrValue(zclApp_FirstEP.EndPoint, ZCL_INTERCOM, ATTRID_STATE);
    // bdb_RepChangedAttrValue(zclApp_FirstEP.EndPoint, ZCL_INTERCOM, ATTRID_MODEOPEN);
    // bdb_RepChangedAttrValue(zclApp_FirstEP.EndPoint, ZCL_INTERCOM, ATTRID_MODESOUND);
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
