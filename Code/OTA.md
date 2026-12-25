# Zigbee OTA (experimental)

The firmware contains an OTA client, but the GitHub release workflow and OTA
index are not implemented yet. Do not rely on OTA until updates and recovery
have been tested on hardware.

The initial OTA-capable firmware must be flashed over serial. Check that the
installed bootloader supports rollback and that the partition table matches
`partitions.csv`; do not overwrite existing Zigbee or NVS data when upgrading.
Keep serial recovery available.

The current private test identity is manufacturer `0x1234`, image type `0x0001`
and file version `1` in `main/include/zigbee_ota.hpp`. The manufacturer code is
an example, not an assigned manufacturer identity. Resolve the permanent
identity before distributing firmware. Each later firmware build must increment
the compiled file version and use that same version in its OTA image header.
The light endpoint exposes this number as a decimal string in the standard
Basic cluster `SWBuildID` attribute (`0x4000`). Zigbee2MQTT reads it as the
software build ID during device interview; re-interview after flashing if the
previously cached version is shown.

Only a Zigbee OTA file with a 56-byte mandatory header, no optional fields, and
one upgrade-image sub-element is accepted. Espressif's
[image builder](https://github.com/espressif/esp-zigbee-sdk/tree/main/tools/image_builder_tool)
can create this format from the application binary. Match the manufacturer,
image type, and version to the target firmware. The OTA file is not the raw
application binary.

The external converter enables OTA and matches both the current model identifier
and its previously configured spelling. Install it in Zigbee2MQTT and
re-interview the device. Configure a trusted Zigbee2MQTT OTA index when one is
available. See the [Zigbee2MQTT OTA documentation](https://www.zigbee2mqtt.io/guide/usage/ota_updates.html).

Before normal use, test a complete update and verify pairing, saved settings,
and LED behavior. Also test interrupted transfers, power loss, rollback, and
serial recovery. Image-format validation and ESP-IDF image validation are not
a substitute for signed firmware or a trusted release source.

## Serial logging

Use `idf.py -p COM3 monitor` (replace `COM3` with the controller's port).
The `rgbw-controller` tag logs the current firmware version at startup.
The `zigbee-ota` tag logs image offers, download progress at roughly 10%
intervals, validation, aborts, and errors. The `ota-boot` tag logs first-boot
confirmation or rollback. Logs report received OTA-file bytes, including its
header, rather than only firmware payload bytes.

## Rollback behavior

The inactive application slot is selected for boot only after the image has
been received and validated and the OTA transfer finishes. Aborted or invalid
transfers leave the running firmware selected.

On the first boot of an update, the firmware allows 60 seconds for local
initialization and successful Zigbee stack startup. If both succeed, it confirms
the image; if startup fails or times out, it requests rollback and reboot.
Zigbee network availability is not required for confirmation. A reset before
confirmation also causes the rollback-enabled bootloader to select the previous
bootable application. The trial firmware will not erase the default NVS
partition when its initialization fails.

Rollback requires a rollback-enabled **installed bootloader**, a compatible
partition table, and a bootable previous application. The timeout requires the
FreeRTOS scheduler to run; failures after confirmation are not automatically
detected. App rollback does not revert NVS or other data changes, so firmware
updates must keep persistent data compatible with the previous version.
If rollback cannot be started, the error is logged and serial recovery may be
required. Hardware recovery and power-interruption tests are still required.
