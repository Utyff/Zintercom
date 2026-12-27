#ifndef ZCL_APP_H
#define ZCL_APP_H

#ifdef __cplusplus
extern "C" {
#endif

/*********************************************************************
 * INCLUDES
 */
#include "version.h"
#include "zcl.h"

/*********************************************************************
 * CONSTANTS
 */
#define APP_REPORT_DELAY ((uint32)60 * (uint32)1000) // 1 minute
// Application Events
#define APP_REPORT_EVT 0x0001
#define APP_SAVE_ATTRS_EVT 0x0002
#define APP_BELL_STOP_EVT 0x0004
#define APP_TALK_START_EVT 0x0008
#define APP_OPEN_DOOR_EVT 0x0010
#define APP_RING_END_EVT 0x0020
#define APP_WORK_LED_EVT 0x0040
#define APP_BTN_CLICK_EVT 0x0080
#define APP_BTN_HOLD_EVT 0x0100
#define APP_BTN_DOUBLE_EVT 0x0200
#if defined(ZIC_BATTERY_MODE)
#define APP_GOTO_SLEEP_EVT 0x0400

// One-shot re-apply of the Smart sleep poll rate after network recovery.
// zstack-lib commissioning.c resets the poll rate 10 s after (re)connect
// (APP_COMMISSIONING_CLOCK_DOWN_POLING_RATE_EVT -> zclCommissioning_Sleep),
// which would silently override the Smart sleep mode, so we re-apply with a
// delay that outlives that reset.
#define APP_SMART_SLEEP_EVT 0x0800
#endif

/*********************************************************************
 * MACROS
 */
#define NW_APP_CONFIG 0x0402

#define R ACCESS_CONTROL_READ
// ACCESS_CONTROL_AUTH_WRITE
#define RW (R | ACCESS_CONTROL_WRITE | ACCESS_CONTROL_AUTH_WRITE)
#define RR (R | ACCESS_REPORTABLE)

// READ REPORT WRITE
#define RRW (R | ACCESS_REPORTABLE | ACCESS_CONTROL_WRITE | ACCESS_CONTROL_AUTH_WRITE)

#define BASIC ZCL_CLUSTER_ID_GEN_BASIC
#define GEN_ON_OFF ZCL_CLUSTER_ID_GEN_ON_OFF
#define POWER_CFG ZCL_CLUSTER_ID_GEN_POWER_CFG

// custom Zigbee clusterId - ZIntercom
#define ZCL_INTERCOM 0x0101

#define ATTRID_STATE 0x0050
#define ATTRID_MODEOPEN 0x0051
#define ATTRID_MODESOUND 0x0052
#define ATTRID_TIMERING 0x0053
#define ATTRID_TIMETALK 0x0054
#define ATTRID_TIMEOPEN 0x0055
#define ATTRID_TIMEBELL 0x0057
#define ATTRID_TIMEREPORT 0x0056

// Smart sleep mode (ported from MODKAM-Flower): the mode switch attribute
// ComparisonPreviousData3, id 0x0216 in cluster genPowerCfg (POWER_CFG).
#define ATTRID_ComparisonPreviousData3 0x0216

// Poll rate (ms) used while Smart mode is enabled: the end device polls
// the parent periodically ("smart" sleep), instead of poll rate 0
// (sleep only until the next poll/keep-alive timeout, parent buffers).
#define SMART_SLEEP_POLL_RATE 6500

#define TIMER_RESTART TRUE
#define TIMER_START FALSE

#define ZCL_UINT8 ZCL_DATATYPE_UINT8
#define ZCL_UINT16 ZCL_DATATYPE_UINT16
#define ZCL_INT16 ZCL_DATATYPE_INT16
#define ZCL_INT8 ZCL_DATATYPE_INT8
#define ZCL_INT32 ZCL_DATATYPE_INT32
#define ZCL_UINT32 ZCL_DATATYPE_UINT32
#define ZCL_SINGLE ZCL_DATATYPE_SINGLE_PREC
/*********************************************************************
 * TYPEDEFS
 */

typedef enum { Never, Once, Always, Drop } WorkMode_t;

typedef enum {
    Idle,
    Ring,
    Talk,
    Open,
    Dropped // never used as state
} WorkState_t;

#define SOUND_DISABLED false
#define SOUND_ENABLED true

typedef struct {
    WorkMode_t ModeOpen;
    uint8 ModeSound;
    uint8 TimeRing;
    uint8 TimeTalk;
    uint8 TimeOpen;
    uint8 TimeBell;
    uint8 TimeReport;
    bool Smart; // Smart sleep mode: periodic poll instead of deep sleep
} application_config_t;

typedef struct {
    WorkState_t State;
    byte clicks;
} device_state_t;

/*********************************************************************
 * VARIABLES
 */

extern SimpleDescriptionFormat_t zclApp_FirstEP;
extern CONST zclAttrRec_t zclApp_AttrsFirstEP[];
extern CONST uint8 zclApp_AttrsCount;

extern const uint8 zclApp_ManufacturerName[];
extern const uint8 zclApp_ModelId[];
extern const uint8 zclApp_PowerSource;

extern uint8 zclApp_BatteryVoltage;
extern uint8 zclApp_BatteryPercentageRemainig;
extern uint16 zclApp_BatteryVoltageRawAdc;

extern application_config_t zclApp_Config;
extern device_state_t zclApp_State;

/*********************************************************************
 * FUNCTIONS
 */

/*
 * Initialization for the task
 */
extern void zclApp_Init(byte task_id);

/*
 *  Event Process for the task
 */
extern UINT16 zclApp_event_loop(byte task_id, UINT16 events);

extern void zclApp_ResetAttributesToDefaultValues(void);

/*********************************************************************
 *********************************************************************/

#ifdef __cplusplus
}
#endif

#endif /* ZCL_APP_H */
