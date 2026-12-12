// Zigbee2MQTT external converter for the AVATTO TRV06 (_TZE200_hvaxb2tc) running the open firmware.
// Copy to <z2m data>/external_converters/ and restart Zigbee2MQTT.
//
// MCU firmware update: put the image (e.g. trv06-2.0.2.ota.bin) into <z2m data>/trv06/ and publish
//   zigbee2mqtt/<device>/set  {"mcu_update": "trv06-2.0.2.ota.bin"}
// Progress is published in "mcu_update_status".
// SPDX-License-Identifier: MIT
import fs from "node:fs";
import path from "node:path";
import * as exposes from "zigbee-herdsman-converters/lib/exposes";
import * as tuya from "zigbee-herdsman-converters/lib/tuya";

const e = exposes.presets;
const ea = exposes.access;

const FW_DIR = "/app/data/trv06";
const PID = "hvaxb2tc";
// zigbee-herdsman serialises these uint32 fields little-endian, but the Zigbee module passes the bytes
// through unchanged to the MCU, whose serial protocol is big-endian -> byte-swap every uint32.
const swap32 = (v) => Buffer.from(Uint32Array.of(v).buffer).readUInt32BE(0);
const KEY_HI = Buffer.from(PID.slice(0, 4), "ascii").readUInt32LE(0);
const KEY_LO = Buffer.from(PID.slice(4, 8), "ascii").readUInt32LE(0);
const jobs = new Map(); // ieee -> {data, version, crc, lastPct}

function crc32(buf) {
    let c = 0xffffffff;
    for (const b of buf) {
        c ^= b;
        for (let k = 0; k < 8; k++) c = (c >>> 1) ^ (0xedb88320 & -(c & 1));
    }
    return (c ^ 0xffffffff) >>> 0;
}

function versionByte(name) {
    const m = /(\d+)\.(\d+)\.(\d+)/.exec(name);
    if (!m) throw new Error("file name must contain a version like 2.0.2");
    const [maj, min, pat] = m.slice(1).map(Number);
    if (maj > 3 || min > 3 || pat > 15) throw new Error("version out of range (max 3.3.15)");
    return (maj << 6) | (min << 4) | pat;
}

const tzMcuUpdate = {
    key: ["mcu_update"],
    convertSet: async (entity, key, value, meta) => {
        const name = path.basename(String(value));
        let data = fs.readFileSync(path.join(FW_DIR, name));
        if (data.length % 4) data = Buffer.concat([data, Buffer.alloc(4 - (data.length % 4), 0xff)]);
        const job = {data, version: versionByte(name), crc: crc32(data), lastPct: -1};
        jobs.set(meta.device.ieeeAddr, job);
        await entity.command(
            "manuSpecificTuya",
            "mcuOtaNotify",
            {seq: 1, key_hi: KEY_HI, key_lo: KEY_LO, version: job.version, imageSize: swap32(data.length), crc: swap32(job.crc)},
            {disableDefaultResponse: true},
        );
        return {state: {mcu_update_status: `started ${name} (${data.length} B, crc ${job.crc.toString(16)})`}};
    },
};

const fzMcuOta = {
    cluster: "manuSpecificTuya",
    type: ["commandMcuOtaBlockDataRequest", "commandMcuOtaResult", "commandMcuVersionResponse"],
    convert: async (model, msg, publish, options, meta) => {
        const ieee = msg.device.ieeeAddr;
        if (msg.type === "commandMcuVersionResponse") {
            const v = msg.data.version;
            return {mcu_version: `${v >> 6}.${(v >> 4) & 3}.${v & 15}`};
        }
        const job = jobs.get(ieee);
        if (msg.type === "commandMcuOtaResult") {
            jobs.delete(ieee);
            return {mcu_update_status: msg.data.status === 0 ? "done, MCU restarting" : "FAILED"};
        }
        if (!job) return;
        const {size, seq} = msg.data;
        const offset = swap32(msg.data.offset);
        const chunk = job.data.subarray(offset, offset + size);
        await msg.endpoint.command(
            "manuSpecificTuya",
            "mcuOtaBlockDataResponse",
            {seq, status: 0, key_hi: KEY_HI, key_lo: KEY_LO, version: job.version, offset: swap32(offset), imageData: [...chunk]},
            {disableDefaultResponse: true},
        );
        const pct = Math.floor(((offset + chunk.length) * 100) / job.data.length);
        if (pct !== job.lastPct && pct % 5 === 0) {
            job.lastPct = pct;
            return {mcu_update_status: `${pct} %`};
        }
    },
};

export default {
    fingerprint: tuya.fingerprint("TS0601", ["_TZE200_hvaxb2tc"]),
    model: "TRV06-open",
    vendor: "AVATTO",
    description: "Thermostatic radiator valve (open firmware, direct valve position control)",
    extend: [tuya.modernExtend.tuyaBase({dp: true, queryOnConfigure: true, queryOnDeviceAnnounce: true})],
    fromZigbee: [fzMcuOta],
    toZigbee: [tzMcuUpdate],
    exposes: [
        e.child_lock(),
        e.battery(),
        e.battery_low(),
        e
            .climate()
            .withSystemMode(["auto", "heat", "off"], ea.STATE_SET)
            .withRunningState(["idle", "heat"], ea.STATE)
            .withSetpoint("current_heating_setpoint", 5, 35, 0.5, ea.STATE_SET)
            .withLocalTemperature(ea.STATE)
            .withLocalTemperatureCalibration(-9, 9, 0.1, ea.STATE_SET)
            .withPiHeatingDemand(ea.STATE),
        ...tuya.exposes.scheduleAllDays(ea.STATE_SET, "HH:MM/C HH:MM/C HH:MM/C HH:MM/C HH:MM/C HH:MM/C"),
        e.binary("frost_protection", ea.STATE_SET, "ON", "OFF")
            .withDescription("In off mode, open valve below 5 °C and close at 8 °C (disabled in manual_valve mode)."),
        e.binary("scale_protection", ea.STATE_SET, "ON", "OFF")
            .withDescription("Every 14 days, fully open valve for 30 s to prevent calcification (disabled in manual_valve mode)."),
        e.numeric("valve_position", ea.STATE_SET).withUnit("%").withValueMin(0).withValueMax(100)
            .withDescription("Valve position: 0 % = fully open, 100 % = fully closed. Writing it switches to manual valve mode."),
        e.binary("manual_valve", ea.STATE_SET, "ON", "OFF")
            .withDescription("ON locks the valve at valve_position and overrides all automatic logic; set OFF to resume regulation."),
        e.enum("calibrate", ea.SET, ["calibrate"]).withDescription("Re-run the end-stop calibration of the valve motor."),
        e.binary("motor_reversed", ea.STATE_SET, "ON", "OFF").withDescription("Swap the motor direction."),
        e.binary("fault", ea.STATE, true, false).withDescription("Motor / valve error (end stop not found)."),
        e.text("mcu_update", ea.SET).withDescription(`File name of an MCU image in ${FW_DIR} to install over Zigbee.`),
        e.text("mcu_update_status", ea.STATE).withDescription("Progress of the MCU firmware update."),
    ],
    meta: {
        tuyaDatapoints: [
            [2, "system_mode", tuya.valueConverterBasic.lookup({auto: tuya.enum(0), heat: tuya.enum(1), off: tuya.enum(2)})],
            [3, "running_state", tuya.valueConverterBasic.lookup({heat: tuya.enum(0), idle: tuya.enum(1)})],
            [4, "current_heating_setpoint", tuya.valueConverter.divideBy10],
            [5, "local_temperature", tuya.valueConverter.divideBy10],
            [6, "battery", tuya.valueConverter.raw],
            [7, "child_lock", tuya.valueConverter.lockUnlock],
            [28, "schedule_wednesday", tuya.valueConverter.thermostatScheduleDayMultiDPWithDayNumber(1, 6)],
            [29, "schedule_thursday", tuya.valueConverter.thermostatScheduleDayMultiDPWithDayNumber(2, 6)],
            [30, "schedule_friday", tuya.valueConverter.thermostatScheduleDayMultiDPWithDayNumber(3, 6)],
            [31, "schedule_saturday", tuya.valueConverter.thermostatScheduleDayMultiDPWithDayNumber(4, 6)],
            [32, "schedule_sunday", tuya.valueConverter.thermostatScheduleDayMultiDPWithDayNumber(5, 6)],
            [33, "schedule_monday", tuya.valueConverter.thermostatScheduleDayMultiDPWithDayNumber(6, 6)],
            [34, "schedule_tuesday", tuya.valueConverter.thermostatScheduleDayMultiDPWithDayNumber(7, 6)],
            [35, null, {from: (v, meta, options, publish) => {
                publish({fault: (v & 1) !== 0, battery_low: (v & 2) !== 0});
            }}],
            [36, "frost_protection", tuya.valueConverter.onOff],
            [39, "scale_protection", tuya.valueConverter.onOff],
            [47, "local_temperature_calibration", tuya.valueConverter.divideBy10],
            [101, "pi_heating_demand", tuya.valueConverter.raw],
            [102, "valve_position", tuya.valueConverter.raw],
            [103, "manual_valve", tuya.valueConverter.onOff],
            [104, "calibrate", tuya.valueConverterBasic.lookup({calibrate: true})],
            [105, "motor_reversed", tuya.valueConverter.onOff],
        ],
    },
};
