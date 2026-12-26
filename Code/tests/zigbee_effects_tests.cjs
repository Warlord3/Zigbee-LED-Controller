const assert = require('node:assert/strict');
const fs = require('node:fs');
const vm = require('node:vm');

async function main() {
    let lightOptions;
    const extension = {
        deviceAddCustomCluster: (name, definition) => ({name, definition}),
        light: (options) => { lightOptions = options; return {}; },
    };
    const expose = () => ({
        withValueMin() { return this; },
        withValueMax() { return this; },
        withValueStep() { return this; },
        withDescription() { return this; },
    });
    const modules = {
        'zigbee-herdsman-converters/lib/modernExtend': extension,
        'zigbee-herdsman-converters/lib/exposes': {
            presets: {enum: expose, numeric: expose},
            access: {ALL: 7, STATE_GET: 5},
        },
        'zigbee-herdsman': {Zcl: {DataType: {UINT8: 0x20, UINT32: 0x23}}},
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
    await to.convertGet(entity, 'led_status');
    assert.equal(reads[0].attributes[0], 'ledStatus');
    const report = from.convert(null, {data: {effect: 2, speed: 10, ledStatus: 0}});
    assert.equal(report.lighting_effect, 'breathing');
    assert.equal(report.effect_speed, 10);
    assert.equal(report.led_status, 0);
    assert.equal(from.convert(null, {data: {effect: 0}}).lighting_effect, 'static');

    const colorOrderTo = definition.toZigbee[1];
    const colorOrderFrom = definition.fromZigbee[1];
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

    const configured = [];
    const endpoint = {
        bind: async (...args) => configured.push(['bind', ...args]),
        configureReporting: async (...args) => configured.push(['report', ...args]),
        read: async (...args) => configured.push(['read', ...args]),
    };
    await definition.configure({getEndpoint: (id) => {
        assert.equal(id, 10);
        return endpoint;
    }}, {});
    assert.deepEqual(configured.map((entry) => entry[0]), ['bind', 'report', 'read', 'bind', 'report', 'read']);
    assert.equal(configured[3][1], 'rgbwColorOrder');
    assert.equal(configured[4][2][1].attribute, 'whiteTemperature');
    assert.equal(configured[5][2][1], 'whiteTemperature');
}

main().catch((error) => {
    console.error(error);
    process.exitCode = 1;
});
