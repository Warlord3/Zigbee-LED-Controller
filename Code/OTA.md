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
