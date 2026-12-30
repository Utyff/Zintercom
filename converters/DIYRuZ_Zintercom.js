const {toZigbee} = require('zigbee-herdsman-converters');
const {
    battery,
    binary,
    numeric,
    enumLookup,
    bindCluster,
    setupConfigureForReporting,
} = require('zigbee-herdsman-converters/lib/modernExtend');

const definition = {
    zigbeeModel: ["DIY_Zintercom"],
    model: "DIYRuZ_Zintercom",
    vendor: "DIYRuZ",
    description: "Matrix intercom auto opener (https://diyruz.github.io/posts/zintercom/)",
    icon: "https://raw.githubusercontent.com/utyff/Zintercom/master/images/z2m.png",
    extend: [
        // --- closuresDoorLock cluster, vendor attributes 0x0050..0x0057 ---

        // Read-only state; reporting configured separately below (old converter
        // did not allow set/get of `state` itself).
        enumLookup({
            name: "state",
            lookup: {"Idle": 0, "Ring": 1, "Talk": 2, "Open": 3, "Drop": 4},
            cluster: "closuresDoorLock",
            attribute: {ID: 0x0050, type: 0x30},
            access: "STATE",
            description: "Current state",
        }),
        enumLookup({
            name: "mode",
            lookup: {"Never": 0, "Once": 1, "Always": 2, "Drop": 3},
            cluster: "closuresDoorLock",
            attribute: {ID: 0x0051, type: 0x30},
            access: "ALL",
            description: "Select open mode",
        }),
        binary({
            name: "sound",
            valueOn: ["ON", 1],
            valueOff: ["OFF", 0],
            cluster: "closuresDoorLock",
            attribute: {ID: 0x0052, type: 0x10},
            access: "ALL",
            description: "Enable or disable sound",
        }),
        numeric({
            name: "time_ring",
            unit: "sec",
            cluster: "closuresDoorLock",
            attribute: {ID: 0x0053, type: 0x20},
            access: "ALL",
            description: "Time to ring before answer",
        }),
        numeric({
            name: "time_talk",
            unit: "sec",
            cluster: "closuresDoorLock",
            attribute: {ID: 0x0054, type: 0x20},
            access: "ALL",
            description: "Time to hold before open",
        }),
        numeric({
            name: "time_open",
            unit: "sec",
            cluster: "closuresDoorLock",
            attribute: {ID: 0x0055, type: 0x20},
            access: "ALL",
            description: "Time to open before end",
        }),
        numeric({
            name: "time_bell",
            unit: "sec",
            cluster: "closuresDoorLock",
            attribute: {ID: 0x0057, type: 0x20},
            access: "ALL",
            description: "Time after last bell to finish ring",
        }),
        numeric({
            name: "time_report",
            unit: "min",
            cluster: "closuresDoorLock",
            attribute: {ID: 0x0056, type: 0x20},
            access: "ALL",
            description: "Reporting interval",
        }),

        // Reporting for `state` (0x0050): min 0, max 3600, change 0.
        // bindCluster is not used for this attribute - reporting setup binds it.
        // `configure` must be an array: z2m calls ext.configure.filter(...).
        {
            configure: [setupConfigureForReporting(
                "closuresDoorLock", {ID: 0x0050, type: 0x30},
                {config: {min: 0, max: 3600, change: 0}, access: "STATE"},
            )],
            isModernExtend: true,
        },

        // --- genPowerCfg cluster: smart sleep (attribute 0x0216) ---
        // Published as "ON"/"OFF" strings (valueOn/valueOff), so z2m frontend
        // renders the switch correctly without a custom value_template.
        binary({
            name: "smart_sleep",
            valueOn: ["ON", 1],
            valueOff: ["OFF", 0],
            cluster: "genPowerCfg",
            attribute: {ID: 0x0216, type: 0x10},
            access: "ALL",
            description: "Smart sleep mode: ON - periodic poll (commands arrive "
                + "with a small delay), OFF - deep sleep (commands are executed "
                + "on the next wake-up)",
        }),

        // Bind genPowerCfg (battery cluster reporting is bound by battery() below).
        bindCluster({cluster: "genPowerCfg"}),

        // Battery with reporting as in the old converter (min 0, max 3600, change 0).
        battery({
            percentage: true,
            lowStatus: false,
            voltage: true,
            percentageReportingConfig: {min: 0, max: 3600, change: 0},
            voltageReportingConfig: {min: 0, max: 3600, change: 0},
        }),
    ],
    toZigbee: [toZigbee.factory_reset],
};

module.exports = definition;