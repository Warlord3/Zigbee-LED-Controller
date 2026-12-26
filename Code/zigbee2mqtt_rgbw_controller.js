import * as m from 'zigbee-herdsman-converters/lib/modernExtend';
import * as exposes from 'zigbee-herdsman-converters/lib/exposes';
import {Zcl} from 'zigbee-herdsman';

const effects = ['static', 'rainbow', 'breathing', 'fire'];
const cluster = 'rgbwEffects';
const effectsCluster = m.deviceAddCustomCluster(cluster, {
    name: cluster,
    ID: 0xFC01,
    attributes: {
        effect: {name: 'effect', ID: 0x0000, type: Zcl.DataType.UINT8, write: true, report: true, min: 0, max: 3},
        speed: {name: 'speed', ID: 0x0001, type: Zcl.DataType.UINT8, write: true, report: true, min: 1, max: 255},
        ledStatus: {name: 'ledStatus', ID: 0x0002, type: Zcl.DataType.UINT32, report: true},
    },
    commands: {},
    commandsResponse: {},
});
const colorOrderClusterName = 'rgbwColorOrder';
const colorOrders = ['RGBW', 'GRBW'];
const colorOrderCluster = m.deviceAddCustomCluster(colorOrderClusterName, {
    name: colorOrderClusterName,
    ID: 0xFC02,
    attributes: {
        colorOrder: {name: 'colorOrder', ID: 0x0000, type: Zcl.DataType.UINT8, write: true, report: true, min: 0, max: 1},
    },
    commands: {},
    commandsResponse: {},
});

export default {
    // Diese beiden Werte findest du in Zigbee2MQTT unter dem Gerät -> Tab "Über" (About)
    zigbeeModel: ['RGBW-Controller', 'RGBW-CONTROLLER'],
    model: 'RGBW-CONTROLLER',
    vendor: 'Jan Eric Traut',
    description: 'Eigener RGBW LED-Controller',
    ota: true,
    exposes: [
        exposes.presets.enum('lighting_effect', exposes.access.ALL, effects),
        exposes.presets.numeric('effect_speed', exposes.access.ALL).withValueMin(1).withValueMax(255).withValueStep(1),
        exposes.presets.numeric('led_status', exposes.access.STATE_GET).withDescription('ESP-IDF LED driver status (0 means OK)'),
        exposes.presets.enum('color_order', exposes.access.ALL, colorOrders).withDescription('Physical LED channel order'),
    ],
    fromZigbee: [{
        cluster,
        type: ['attributeReport', 'readResponse'],
        convert: (model, msg) => {
            const result = {};
            if (msg.data.effect !== undefined && effects[msg.data.effect] !== undefined) result.lighting_effect = effects[msg.data.effect];
            if (msg.data.speed !== undefined) result.effect_speed = msg.data.speed;
            if (msg.data.ledStatus !== undefined) result.led_status = msg.data.ledStatus;
            return result;
        },
    }, {
        cluster: colorOrderClusterName,
        type: ['attributeReport', 'readResponse'],
        convert: (model, msg) => {
            const order = colorOrders[msg.data.colorOrder];
            return order === undefined ? {} : {color_order: order};
        },
    }],
    toZigbee: [{
        key: ['lighting_effect', 'effect_speed', 'led_status'],
        convertSet: async (entity, key, value) => {
            if (key === 'lighting_effect') {
                const index = effects.indexOf(value);
                if (index < 0) throw new Error(`Unknown lighting effect: ${value}`);
                await entity.write(cluster, {effect: index});
            } else if (key === 'effect_speed') {
                if (!Number.isInteger(value) || value < 1 || value > 255) throw new Error('Effect speed must be an integer from 1 to 255');
                await entity.write(cluster, {speed: value});
            } else {
                throw new Error(`${key} is read-only`);
            }
            return {state: {[key]: value}};
        },
        convertGet: async (entity, key) => {
            await entity.read(cluster, [{lighting_effect: 'effect', effect_speed: 'speed', led_status: 'ledStatus'}[key]]);
        },
    }, {
        key: ['color_order'],
        convertSet: async (entity, key, value) => {
            const order = colorOrders.indexOf(value);
            if (order < 0) throw new Error(`Unknown color order: ${value}`);
            await entity.write(colorOrderClusterName, {colorOrder: order});
            return {state: {[key]: value}};
        },
        convertGet: async (entity) => {
            await entity.read(colorOrderClusterName, ['colorOrder']);
        },
    }],
    configure: async (device, coordinatorEndpoint) => {
        const endpoint = device.getEndpoint(10);
        await endpoint.bind(cluster, coordinatorEndpoint);
        await endpoint.configureReporting(cluster, [
            {attribute: 'effect', minimumReportInterval: 0, maximumReportInterval: 3600, reportableChange: 1},
            {attribute: 'speed', minimumReportInterval: 0, maximumReportInterval: 3600, reportableChange: 1},
            {attribute: 'ledStatus', minimumReportInterval: 0, maximumReportInterval: 3600, reportableChange: 1},
        ]);
        await endpoint.read(cluster, ['effect', 'speed', 'ledStatus']);
        await endpoint.bind(colorOrderClusterName, coordinatorEndpoint);
        await endpoint.configureReporting(colorOrderClusterName, [
            {attribute: 'colorOrder', minimumReportInterval: 0, maximumReportInterval: 3600, reportableChange: 1},
        ]);
        await endpoint.read(colorOrderClusterName, ['colorOrder']);
    },

    // Aktiviert standardmäßig Ein/Aus, Helligkeit, Farbe (XY/HS) und Farbtemperatur
    extend: [
        effectsCluster,
        colorOrderCluster,
        m.light({
            colorTemp: { range: [153, 500] }, // Mired-Bereich (ggf. anpassen)
            color: { modes: ['xy', 'hs'] },  // Unterstützte Farbmodi

        }),
    ],
};