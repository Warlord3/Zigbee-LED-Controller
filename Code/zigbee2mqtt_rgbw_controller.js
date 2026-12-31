import * as m from 'zigbee-herdsman-converters/lib/modernExtend';
import * as exposes from 'zigbee-herdsman-converters/lib/exposes';
import { Zcl } from 'zigbee-herdsman';

const effects = ['static', 'rainbow', 'breathing', 'fire', 'sunrise', 'sunset', 'sun_cycle'];
const cluster = 'rgbwEffects';
const effectsCluster = m.deviceAddCustomCluster(cluster, {
    name: cluster,
    ID: 0xFC01,
    attributes: {
        effect: { name: 'effect', ID: 0x0000, type: Zcl.DataType.UINT8, write: true, report: true, min: 0, max: 6 },
        speed: { name: 'speed', ID: 0x0001, type: Zcl.DataType.UINT8, write: true, report: true, min: 1, max: 255 },
    },
    commands: {
        restartEffect: { name: 'restartEffect', ID: 0x00, parameters: [] },
    },
    commandsResponse: {},
});
const colorOrderClusterName = 'rgbwColorOrder';
const colorOrders = ['RGBW', 'GRBW'];
const whiteTemperatures = ['warm_white', 'neutral_white', 'cold_white'];
const colorOrderCluster = m.deviceAddCustomCluster(colorOrderClusterName, {
    name: colorOrderClusterName,
    ID: 0xFC02,
    attributes: {
        colorOrder: { name: 'colorOrder', ID: 0x0000, type: Zcl.DataType.UINT8, write: true, report: true, min: 0, max: 1 },
        whiteTemperature: { name: 'whiteTemperature', ID: 0x0001, type: Zcl.DataType.UINT8, write: true, report: true, min: 0, max: 2 },
    },
    commands: {},
    commandsResponse: {},
});
const buttonEventsClusterName = 'rgbwButtonEvents';
const buttonEventTypes = [undefined, 'single', 'double', 'long'];
const buttonActions = [1, 2].flatMap((button) =>
    buttonEventTypes.slice(1).map((event) => `button_${button}_${event}`));
const buttonEventsCluster = m.deviceAddCustomCluster(buttonEventsClusterName, {
    name: buttonEventsClusterName,
    ID: 0xFC03,
    attributes: {
        button1Event: { name: 'button1Event', ID: 0x0000, type: Zcl.DataType.UINT8, report: true },
        button2Event: { name: 'button2Event', ID: 0x0001, type: Zcl.DataType.UINT8, report: true },
    },
    commands: {},
    commandsResponse: {},
});
const configureDevice = async (device, coordinatorEndpoint) => {
    const endpoint = device.getEndpoint(10);
    await endpoint.bind(cluster, coordinatorEndpoint);
    await endpoint.configureReporting(cluster, [
        { attribute: 'effect', minimumReportInterval: 0, maximumReportInterval: 3600, reportableChange: 1 },
        { attribute: 'speed', minimumReportInterval: 0, maximumReportInterval: 3600, reportableChange: 1 },
    ]);
    await endpoint.read(cluster, ['effect', 'speed']);
    await endpoint.bind(colorOrderClusterName, coordinatorEndpoint);
    await endpoint.configureReporting(colorOrderClusterName, [
        { attribute: 'colorOrder', minimumReportInterval: 0, maximumReportInterval: 3600, reportableChange: 1 },
        { attribute: 'whiteTemperature', minimumReportInterval: 0, maximumReportInterval: 3600, reportableChange: 1 },
    ]);
    await endpoint.read(colorOrderClusterName, ['colorOrder', 'whiteTemperature']);
    await endpoint.bind(buttonEventsClusterName, coordinatorEndpoint);
};

export default {
    // Diese beiden Werte findest du in Zigbee2MQTT unter dem Gerät -> Tab "Über" (About)
    zigbeeModel: ['RGBW-Controller', 'RGBW-CONTROLLER'],
    model: 'RGBW-CONTROLLER',
    vendor: 'Jan Eric Traut',
    description: 'Eigener RGBW LED-Controller',
    ota: true,
    onEvent: async (event) => {
        if (event.type === 'deviceAnnounce') {
            await event.data.device.getEndpoint(10).read('genOnOff', ['onOff']);
        }
    },
    exposes: [
        exposes.presets.enum('lighting_effect', exposes.access.ALL, effects),
        exposes.presets.numeric('effect_speed', exposes.access.ALL).withValueMin(1).withValueMax(255).withValueStep(1),
        exposes.presets.enum('effect_restart', exposes.access.SET, ['restart'])
            .withDescription('Restart the current effect from the beginning'),
        exposes.presets.enum('color_order', exposes.access.ALL, colorOrders)
            .withDescription('Physical LED channel order').withCategory('config'),
        exposes.presets.enum('white_led_temperature', exposes.access.ALL, whiteTemperatures)
            .withDescription('Dedicated white LED: 2700 K, 4000 K, or 6500 K').withCategory('config'),
        exposes.presets.enum('button_1_action', exposes.access.STATE, buttonEventTypes.slice(1))
            .withDescription('Last action from button 1'),
        exposes.presets.enum('button_2_action', exposes.access.STATE, buttonEventTypes.slice(1))
            .withDescription('Last action from button 2'),
        exposes.presets.action(buttonActions),
    ],
    fromZigbee: [{
        cluster,
        type: ['attributeReport', 'readResponse'],
        convert: (model, msg) => {
            const result = {};
            if (msg.data.effect !== undefined && effects[msg.data.effect] !== undefined) result.lighting_effect = effects[msg.data.effect];
            if (msg.data.speed !== undefined) result.effect_speed = msg.data.speed;
            return result;
        },
    }, {
        cluster: colorOrderClusterName,
        type: ['attributeReport', 'readResponse'],
        convert: (model, msg) => {
            const order = colorOrders[msg.data.colorOrder];
            const temperature = whiteTemperatures[msg.data.whiteTemperature];
            const result = {};
            if (order !== undefined) result.color_order = order;
            if (temperature !== undefined) result.white_led_temperature = temperature;
            return result;
        },
    }, {
        cluster: buttonEventsClusterName,
        type: ['attributeReport', 'readResponse'],
        convert: (model, msg) => {
            const result = {};
            for (const [button, attribute] of [[1, 'button1Event'], [2, 'button2Event']]) {
                const event = buttonEventTypes[msg.data[attribute]];
                if (event !== undefined) {
                    result[`button_${button}_action`] = event;
                    result.action = `button_${button}_${event}`;
                }
            }
            return result;
        },
    }],
    toZigbee: [{
        key: ['lighting_effect', 'effect_speed', 'effect_restart'],
        convertSet: async (entity, key, value) => {
            if (key === 'effect_restart') {
                if (value !== 'restart') throw new Error(`Invalid effect_restart: ${value}`);
                await entity.command(cluster, 'restartEffect', {});
                return { state: {} };
            }
            if (key === 'lighting_effect') {
                const index = effects.indexOf(value);
                if (index < 0) throw new Error(`Unknown lighting effect: ${value}`);
                await entity.write(cluster, { effect: index });
            } else if (key === 'effect_speed') {
                if (!Number.isInteger(value) || value < 1 || value > 255) throw new Error('Effect speed must be an integer from 1 to 255');
                await entity.write(cluster, { speed: value });
            } else {
                throw new Error(`${key} is read-only`);
            }
            return { state: { [key]: value } };
        },
        convertGet: async (entity, key) => {
            await entity.read(cluster, [{ lighting_effect: 'effect', effect_speed: 'speed' }[key]]);
        },
    }, {
        key: ['color_order', 'white_led_temperature'],
        convertSet: async (entity, key, value) => {
            const values = key === 'color_order' ? colorOrders : whiteTemperatures;
            const attribute = key === 'color_order' ? 'colorOrder' : 'whiteTemperature';
            const selection = values.indexOf(value);
            if (selection < 0) throw new Error(`Invalid ${key}: ${value}`);
            await entity.write(colorOrderClusterName, { [attribute]: selection });
            return { state: { [key]: value } };
        },
        convertGet: async (entity, key) => {
            await entity.read(colorOrderClusterName, [key === 'color_order' ? 'colorOrder' : 'whiteTemperature']);
        },
    }, {
        key: ['scene_recall_with_transition'],
        convertSet: async (entity, key, value) => {
            if (value === null || typeof value !== 'object' || Array.isArray(value)) {
                throw new Error('scene_recall_with_transition requires {ID, transition, group_id?}');
            }
            const groupid = entity.groupID ?? value.group_id ?? 0;
            const sceneid = value.ID;
            const transition = value.transition;
            if (!Number.isInteger(groupid) || groupid < 0 || groupid > 0xFFF7 ||
                !Number.isInteger(sceneid) || sceneid < 0 || sceneid > 255 || (groupid === 0 && sceneid === 0) ||
                typeof transition !== 'number' || !Number.isFinite(transition) || transition < 0 || transition > 6553.4) {
                throw new Error('Invalid scene ID, group ID, or transition (0 to 6553.4 seconds)');
            }
            await entity.command('genScenes', 'recall', {
                groupid, sceneid, transitionTime: Math.round(transition * 10),
            }, { disableDefaultResponse: true });
            return { state: {} };
        },
    }],
    // Aktiviert standardmäßig Ein/Aus, Helligkeit, Farbe (XY/HS) und Farbtemperatur
    extend: [
        effectsCluster,
        colorOrderCluster,
        buttonEventsCluster,
        { isModernExtend: true, configure: [configureDevice] },
        m.light({
            effect: false,
            colorTemp: { range: [153, 500], startup: false }, // Mired-Bereich (ggf. anpassen)
            color: { modes: ['xy', 'hs'] },  // Unterstützte Farbmodi

        }),
    ],
};