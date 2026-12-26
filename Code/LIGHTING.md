# Lighting and effects

The lighting task owns the PWM driver and renders the latest state received
from Zigbee. Rapid changes can be coalesced; LED driver errors are logged and
reported back to the Zigbee task. A successful Zigbee write confirms that a
change was accepted, not that the hardware has already applied it.

Light endpoint 10 also has custom cluster `0xFC01`:

| Attribute | Type | Access | Meaning |
| --- | --- | --- | --- |
| `0x0000` | uint8 | read/write/report | Effect: 0 static, 1 rainbow, 2 breathing, 3 fire |
| `0x0001` | uint8 | read/write/report | Speed, 1-255; default 128 |
| `0x0002` | uint32 | read/report | Latest LED driver status; 0 means success |

Endpoint 10 also exposes color-order cluster `0xFC02`, attribute `0x0000`
(uint8, read/write/report): `0` is RGBW and `1` is GRBW. GRBW is the default;
the selected order is saved across reboots. RGBW maps red to GPIO 19 and green
to GPIO 18; GRBW swaps those channels. Blue and white are unchanged. The order
applies immediately to static colors and effects.

The same cluster has attribute `0x0001` (uint8, read/write/report), selecting
the dedicated white LED's temperature: `0` warm white (2700 K, default),
`1` neutral white (4000 K), or `2` cold white (6500 K). The selection is saved
across reboots.

The legacy white-level cluster `0xFC00` and its endpoint 11 have been removed.
Clients using it must stop sending white-level writes.

Install the updated [Zigbee2MQTT converter](zigbee2mqtt_rgbw_controller.js)
and re-interview the device after endpoint or cluster changes. Then reconfigure the device
in Zigbee2MQTT to run the converter's binding and reporting setup. For example,
publish `{"id":"DEVICE_NAME"}` to `zigbee2mqtt/bridge/request/device/configure`
and check the corresponding response for errors. The converter exposes
`lighting_effect`, `effect_speed`, `led_status`, `color_order` (RGBW or
GRBW), and `white_led_temperature` (`warm_white`, `neutral_white`, or
`cold_white`). The standard light effect control is disabled; use `lighting_effect`
for the custom effects. Effect reports require a binding from endpoint 10, cluster `0xFC01`,
to the coordinator. If the firmware logs `bindings=0`, rerun configuration and
check the Zigbee2MQTT response.

Color-temperature mode uses the white channel alone at its selected preset.
Cooler settings add blue; warmer settings add red. The white channel stays
at the requested brightness. This is an approximate, uncalibrated mix; actual
color and brightness depend on the LEDs.
Temperature controls the white channel in this mode; independent Zigbee
white-level control is not exposed.

Effects and speed are not persisted across reboots. Standard on/off and level
commands continue to control effects. Changing color or color temperature
stops the effect, returns to static color, and reports the effect
attribute to bound Zigbee clients. Rainbow cycles hue
and keeps the white channel; breathing scales the current color and white
channel; fire produces a flickering orange with the white channel off. Speed
controls animation timing; higher is faster.

Serial logs under `zigbee-rgbw` show effects-cluster initialization, effect
and speed writes, rejected values, effect cancellation, and LED status updates.
The `lighting` tag logs task startup, applied effect or speed changes, driver
errors, and recovery. It also logs the logical, brightness-scaled RGBW values
when a static state is applied, before the physical color-order mapping.
Animation frames are not logged.

The firmware build and host tests do not replace testing on the controller.
Verify pairing, reporting, invalid writes, power/brightness behavior, and
effects with the intended Zigbee2MQTT version and physical LED hardware.
In particular, start an effect and then change the color (including within the
same color mode); verify the light returns to static and the effect attribute
reads `0`. Check red and green in both color orders, then reboot and verify
that the selected order is restored.

The standalone host rendering test compiles `tests/lighting_tests.cpp` and
`components/lighting/LightingEngine.cpp` with include paths for
`tests/host_include`, `components/hardware`, `components/lighting`, and
`components/lighting/color`. The converter test runs with
`node --experimental-vm-modules tests/zigbee_effects_tests.cjs` and mocks the
Zigbee2MQTT APIs.

The effects attribute regression test compiles
`tests/effects_attribute_tests.cpp` and
`components/zigbee/EffectsAttributeWriter.cpp` with include paths for
`tests/effects_stubs` and `components/zigbee`.

The color-order storage test compiles `tests/color_order_storage_tests.cpp`
and `components/zigbee/StateStorage.cpp` with include paths for
`tests/color_order_stubs`, `components/hardware`, `components/lighting/color`,
and `components/zigbee`.
