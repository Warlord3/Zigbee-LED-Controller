# Lighting and effects

The lighting task owns the PWM driver and renders the latest state received
from Zigbee. Rapid changes can be coalesced; LED driver errors are logged and
reported back to the Zigbee task. A successful Zigbee write confirms that a
change was accepted, not that the hardware has already applied it.
After a successful controller reboot and Zigbee network restart, the controller
requests a device announcement. With the updated converter installed, that
announcement prompts Zigbee2MQTT to read the restored on/off state from
endpoint 10. Announcement failures are logged under `zigbee-rgbw`.

During Zigbee network steering and retries, the RGBW output pulses blue. After
a successful join, it turns green for 2 seconds, then returns to the latest
light state. The indicator temporarily overrides the output even when the light
is off, without changing its Zigbee state or saved settings.

Light endpoint 10 also has custom cluster `0xFC01`:

| Attribute | Type | Access | Meaning |
| --- | --- | --- | --- |
| `0x0000` | uint8 | read/write/report | Effect: 0 static, 1 rainbow, 2 breathing, 3 fire, 4 sunrise, 5 sunset, 6 sun cycle |
| `0x0001` | uint8 | read/write/report | Speed, 1-255; default 128 |
| `0x0002` | uint32 | read/report | Latest LED driver status; 0 means success |

Cluster `0xFC01` accepts command `0x00` (restart effect, client to server, no
payload). It restarts the current effect from the beginning, keeping effect,
speed, and power; while off, the effect stays paused at the start. It has no
visible result for the static effect. In Zigbee2MQTT, publish
`{"effect_restart":"restart"}` to the device's `set` topic.

Endpoint 10 also exposes color-order cluster `0xFC02`, attribute `0x0000`
(uint8, read/write/report): `0` is RGBW and `1` is GRBW. GRBW is the default;
the selected order is saved across reboots. RGBW maps red to GPIO 19 and green
to GPIO 18; GRBW swaps those channels. Blue and white are unchanged. The order
applies immediately to static colors and effects.

The same cluster has attribute `0x0001` (uint8, read/write/report), selecting
the dedicated white LED's temperature: `0` warm white (2700 K, default),
`1` neutral white (4000 K), or `2` cold white (6500 K). The selection is saved
across reboots.

The two active-high physical buttons on GPIO 16 and GPIO 17 use internal
pull-downs and report events through endpoint 10's custom cluster `0xFC03`.
Attributes `0x0000` and `0x0001` hold the latest
event for buttons 1 and 2 respectively: `1` single press, `2` double press, and
`3` long press. Zigbee2MQTT converts reports to `action` values
`button_1_single`, `button_1_double`, `button_1_long`, `button_2_single`,
`button_2_double`, and `button_2_long`. Reports require binding endpoint 10's
cluster `0xFC03` to the coordinator; the converter configures this binding.

GPIO 9 is an active-low network-reset button with an internal pull-up. Hold it
for 3 seconds while joined to a Zigbee network to leave and clear Zigbee network
data. The controller restarts 1 second after the leave completes; release the
button before the restart because GPIO 9 is also a boot-strapping pin. A press
while not joined has no effect.

With Zigbee2MQTT Home Assistant discovery enabled, `button_1_action` and
`button_2_action` are read-only sensors showing each button's last action
(`single`, `double`, or `long`). Before the first event they are unknown,
unless Zigbee2MQTT restores a cached action. Repeated identical actions do not
change a sensor's state; use the existing MQTT action device triggers for
automations that must respond to every press.

The legacy white-level cluster `0xFC00` and its endpoint 11 have been removed.
Clients using it must stop sending white-level writes.

Install the updated [Zigbee2MQTT converter](zigbee2mqtt_rgbw_controller.js)
and re-interview the device after endpoint or cluster changes. Then reconfigure the device
in Zigbee2MQTT to run the converter's binding and reporting setup. For example,
publish `{"id":"DEVICE_NAME"}` to `zigbee2mqtt/bridge/request/device/configure`
and check the corresponding response for errors. The converter exposes
`lighting_effect`, `effect_speed`, `color_order` (RGBW or
GRBW), and `white_led_temperature` (`warm_white`, `neutral_white`, or
`cold_white`). Color order and white LED temperature appear under Configuration
in Home Assistant. The effects cluster contains only the effect and speed
attributes; LED driver errors are available in the serial logs. The standard
light effect control is disabled; use `lighting_effect` for the custom effects.
Effect reports require a binding from endpoint 10, cluster `0xFC01`,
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
channel; fire produces a flickering orange with the white channel off. For
these effects, speed 1 uses a 30-second cycle and speed 255 uses a 1-second
cycle. Higher values are faster.

`sunrise` fades from black to red-orange, transitions to warm daylight, and
holds there. `sunset` reverses this sequence and holds at black. `sun_cycle`
repeats both transitions, starting and ending at black. A quarter of each
transition is spent fading between black and red-orange; the remaining three
quarters transition between red-orange and daylight. Speed 1 takes 30 minutes
per transition and speed 255 takes 1 minute; intermediate values are linearly
interpolated. The sun colors are approximate RGBW mixes and depend on the LEDs.

Switching the light off pauses the running effect (any effect), and switching it
on continues from the same point. Brightness changes do not pause it. Changing
the effect or speed restarts it, including while off. The progress is not kept
across reboots.

## Scenes

Endpoint 10 supports Zigbee scene store and recall. Store the current state with
Zigbee2MQTT's `scene_store`: power, brightness, color mode and values, effect,
and effect speed are saved in the device's scene table. Scene settings survive
reboots. Color order and the white LED temperature preset remain device settings
and are not part of a scene. A standard `scene_add` may omit attributes; omitted
attributes remain unchanged. When a standard scene specifies a color without an
effect, it stops the current effect. Zigbee2MQTT converts `scene_add` color
temperatures to XY, so use `scene_store` to retain the dedicated white channel's
temperature mode.

The SDK stores a zero transition time for `scene_store`, even if the scene was
previously created with a transition. To recall a stored effect scene with a
transition, publish for example
`{"scene_recall_with_transition":{"ID":1,"transition":2}}` to the device's
`set` topic. The transition is in seconds (0-6553.4, rounded to 0.1 seconds).
An optional `group_id` addresses a group scene on one device. The device blends
its RGBW output during the transition; other lighting commands interrupt it.
Standard `scene_add` scenes use their configured transition on normal recall.
This custom recall does not update Zigbee2MQTT's cached scene state; attribute
reports update the device state.

The stored effect uses a custom scene extension. Zigbee2MQTT versions that
cannot decode custom scene extensions may fail to view or rename these scenes;
normal store and recall do not require viewing the extension. Test the chosen
Zigbee2MQTT version and physical device, including group recall and reboot.

Serial logs under `zigbee-rgbw` show effects-cluster initialization, effect
and speed writes, rejected values, and effect cancellation.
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
