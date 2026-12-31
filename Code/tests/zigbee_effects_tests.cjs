const assert = require('node:assert/strict');
const fs = require('node:fs');
const vm = require('node:vm');

async function main() {
    let lightOptions;
    const extension = {
        deviceAddCustomCluster: (name, definition) => ({
            isModernExtend: true, configure: [(device) => device.addCustomCluster(name, definition)],
        }),
        light: (options) => { lightOptions = options; return {isModernExtend: true}; },
    };
    const expose = () => ({
        withValueMin() { return this; },
        withValueMax() { return this; },
        withValueStep() { return this; },
        withDescription() { return this; },
        withCategory(category) { this.category = category; return this; },
    });
    const modules = {
        'zigbee-herdsman-converters/lib/modernExtend': extension,
        'zigbee-herdsman-converters/lib/exposes': {
            presets: {
                enum: (name, access, values) => Object.assign(expose(), {name, access, values}),
                numeric: (name, access) => Object.assign(expose(), {name, access}),
                action: (values) => ({type: 'action', values}),
            },
            access: {ALL: 7, STATE: 1, SET: 2, STATE_GET: 5},
        },
        'zigbee-herdsman': {Zcl: {DataType: {UINT8: 0x20}}},
    };
    const code = fs.readFileSync(require('node:path').join(__dirname, '..', 'zigbee2mqtt_rgbw_controller.js'), 'utf8');
    const module = new vm.SourceTextModule(code);
    await module.link((specifier) => {
        const values = modules[specifier];
        assert.ok(values, `Unexpected import: ${specifier}`);
        return new vm.SyntheticModule(Object.keys(values), function () {
            for (const [key, value] of Object.entries(values)) this.setExport(key, value);
        });
    });
    await module.evaluate();
    const definition = module.namespace.default;
    assert.equal(lightOptions.effect, false);
    assert.equal(lightOptions.colorTemp.startup, false);
    assert.deepEqual(definition.exposes.find((item) => item.name === 'lighting_effect').values.slice(-3),
        ['sunrise', 'sunset', 'sun_cycle']);
    for (const name of ['color_order', 'white_led_temperature']) {
        const setting = definition.exposes.find((item) => item.name === name);
        assert.ok(setting);
        assert.equal(setting.access, 7);
        assert.equal(setting.category, 'config');
    }
    assert.equal(definition.toZigbee[0].key.includes('led_status'), false);
    for (const button of [1, 2]) {
        const sensor = definition.exposes.find((item) => item.name === `button_${button}_action`);
        assert.ok(sensor);
        assert.equal(sensor.access, 1);
        assert.deepEqual(sensor.values, ['single', 'double', 'long']);
    }
    assert.deepEqual(definition.exposes.at(-1), {
        type: 'action',
        values: ['button_1_single', 'button_1_double', 'button_1_long',
            'button_2_single', 'button_2_double', 'button_2_long'],
    });
    const to = definition.toZigbee[0];
    const from = definition.fromZigbee[0];
    const writes = [];
    const reads = [];
    const entity = {
        write: async (cluster, data) => writes.push({cluster, data}),
        read: async (cluster, attributes) => reads.push({cluster, attributes}),
    };

    await to.convertSet(entity, 'lighting_effect', 'rainbow');
    assert.equal(writes[0].cluster, 'rgbwEffects');
    assert.equal(writes[0].data.effect, 1);
    await to.convertSet(entity, 'effect_speed', 255);
    assert.equal(writes[1].data.speed, 255);
    await assert.rejects(() => to.convertSet(entity, 'effect_speed', 0));
    await assert.rejects(() => to.convertSet(entity, 'lighting_effect', 'invalid'));
    const report = from.convert(null, {data: {effect: 2, speed: 10, ledStatus: 0}});
    assert.equal(report.lighting_effect, 'breathing');
    assert.equal(report.effect_speed, 10);
    assert.equal(report.led_status, undefined);
    assert.equal(from.convert(null, {data: {effect: 0}}).lighting_effect, 'static');
    const sunWrites = [];
    const sunEntity = {write: async (name, data) => sunWrites.push({name, data})};
    for (const [index, name] of ['sunrise', 'sunset', 'sun_cycle'].entries()) {
        await to.convertSet(sunEntity, 'lighting_effect', name);
        assert.equal(sunWrites[index].data.effect, index + 4);
        assert.equal(from.convert(null, {data: {effect: index + 4}}).lighting_effect, name);
    }
    const restarts = [];
    const restartEntity = {command: async (...args) => restarts.push(args)};
    await to.convertSet(restartEntity, 'effect_restart', 'restart');
    assert.deepEqual(restarts, [['rgbwEffects', 'restartEffect', {}]]);
    await assert.rejects(() => to.convertSet(restartEntity, 'effect_restart', 'stop'));
    assert.equal(restarts.length, 1);
    await to.convertGet(entity, 'lighting_effect');
    assert.equal(reads[0].cluster, 'rgbwEffects');
    assert.equal(reads[0].attributes[0], 'effect');

    const colorOrderTo = definition.toZigbee[1];
    const colorOrderFrom = definition.fromZigbee[1];
    const buttonEventsFrom = definition.fromZigbee[2];
    await colorOrderTo.convertSet(entity, 'color_order', 'RGBW');
    assert.equal(writes[2].cluster, 'rgbwColorOrder');
    assert.equal(writes[2].data.colorOrder, 0);
    await colorOrderTo.convertSet(entity, 'color_order', 'GRBW');
    assert.equal(writes[3].data.colorOrder, 1);
    await assert.rejects(() => colorOrderTo.convertSet(entity, 'color_order', 'BRGW'));
    await colorOrderTo.convertGet(entity, 'color_order');
    assert.equal(reads[1].cluster, 'rgbwColorOrder');
    assert.equal(reads[1].attributes[0], 'colorOrder');
    assert.equal(colorOrderFrom.convert(null, {data: {colorOrder: 1}}).color_order, 'GRBW');
    assert.equal(colorOrderFrom.convert(null, {data: {colorOrder: 0}}).color_order, 'RGBW');
    assert.equal(colorOrderFrom.convert(null, {data: {colorOrder: 2}}).color_order, undefined);
    for (const [index, value] of ['warm_white', 'neutral_white', 'cold_white'].entries()) {
        await colorOrderTo.convertSet(entity, 'white_led_temperature', value);
        assert.equal(writes[4 + index].data.whiteTemperature, index);
        assert.equal(colorOrderFrom.convert(null, {data: {whiteTemperature: index}}).white_led_temperature, value);
    }
    await assert.rejects(() => colorOrderTo.convertSet(entity, 'white_led_temperature', 'invalid'));
    await colorOrderTo.convertGet(entity, 'white_led_temperature');
    assert.equal(reads[2].attributes[0], 'whiteTemperature');
    assert.equal(colorOrderFrom.convert(null, {data: {whiteTemperature: 3}}).white_led_temperature, undefined);
    for (const button of [1, 2]) {
        for (const [index, event] of ['single', 'double', 'long'].entries()) {
            const result = buttonEventsFrom.convert(null, {data: {[`button${button}Event`]: index + 1}});
            assert.equal(result.action, `button_${button}_${event}`);
            assert.equal(result[`button_${button}_action`], event);
            assert.equal(result[`button_${3 - button}_action`], undefined);
        }
    }
    assert.deepEqual(buttonEventsFrom.convert(null, {data: {button1Event: 4}}), {});
    assert.deepEqual(buttonEventsFrom.convert(null, {data: {button2Event: 0}}), {});

    const announcementReads = [];
    const announcedDevice = {
        getEndpoint: (id) => {
            assert.equal(id, 10);
            return {read: async (...args) => announcementReads.push(args)};
        },
    };
    await definition.onEvent({type: 'start', data: {device: announcedDevice}});
    assert.equal(announcementReads.length, 0);
    await definition.onEvent({type: 'deviceAnnounce', data: {device: announcedDevice}});
    assert.deepEqual(announcementReads, [['genOnOff', ['onOff']]]);
    await assert.rejects(() => definition.onEvent({
        type: 'deviceAnnounce',
        data: {device: {getEndpoint: () => ({read: async () => { throw new Error('read failed'); }})}},
    }), /read failed/);

    const sceneTo = definition.toZigbee[2];
    const commands = [];
    const sceneEntity = {command: async (...args) => commands.push(args)};
    await sceneTo.convertSet(sceneEntity, 'scene_recall_with_transition', {ID: 2, transition: 1.5});
    assert.equal(commands[0][0], 'genScenes');
    assert.equal(commands[0][1], 'recall');
    assert.equal(commands[0][2].groupid, 0);
    assert.equal(commands[0][2].sceneid, 2);
    assert.equal(commands[0][2].transitionTime, 15);
    await sceneTo.convertSet({...sceneEntity, groupID: 7}, 'scene_recall_with_transition', {ID: 0, transition: 0});
    assert.equal(commands[1][2].groupid, 7);
    await assert.rejects(() => sceneTo.convertSet(sceneEntity, 'scene_recall_with_transition', {ID: 0, transition: 1}));
    await assert.rejects(() => sceneTo.convertSet(sceneEntity, 'scene_recall_with_transition', {ID: 1, transition: 6553.5}));
    await assert.rejects(() => sceneTo.convertSet(sceneEntity, 'scene_recall_with_transition', null));

    for (const cachedClusters of [[], ['rgbwEffects', 'rgbwColorOrder']]) {
        const registered = new Map(cachedClusters.map((name) => [name, {}]));
        const configured = [];
        const checkCluster = (name) => assert.ok(registered.has(name), `Unregistered cluster: ${name}`);
        const endpoint = {
            bind: async (...args) => { checkCluster(args[0]); configured.push(['bind', ...args]); },
            configureReporting: async (...args) => { checkCluster(args[0]); configured.push(['report', ...args]); },
            read: async (...args) => { checkCluster(args[0]); configured.push(['read', ...args]); },
        };
        const device = {
            addCustomCluster: (name, clusterDefinition) => registered.set(name, clusterDefinition),
            getEndpoint: (id) => { assert.equal(id, 10); return endpoint; },
        };
        const configureFunctions = [
            ...(definition.configure ? [definition.configure] : []),
            ...definition.extend.flatMap((item) => item.configure ?? []),
        ];
        for (const configure of configureFunctions) await configure(device, {});
        assert.deepEqual(Object.keys(registered.get('rgbwEffects').attributes), ['effect', 'speed']);
        assert.equal(registered.get('rgbwEffects').attributes.effect.max, 6);
        assert.equal(registered.get('rgbwEffects').commands.restartEffect.ID, 0);
        assert.deepEqual(configured.map((entry) => entry[0]), ['bind', 'report', 'read', 'bind', 'report', 'read', 'bind']);
        assert.deepEqual(configured[1][2].map((item) => item.attribute), ['effect', 'speed']);
        assert.deepEqual(configured[2][2], ['effect', 'speed']);
        assert.equal(configured[3][1], 'rgbwColorOrder');
        assert.equal(configured[4][2][1].attribute, 'whiteTemperature');
        assert.equal(configured[5][2][1], 'whiteTemperature');
        assert.equal(configured[6][1], 'rgbwButtonEvents');
    }
}

main().catch((error) => {
    console.error(error);
    process.exitCode = 1;
});
