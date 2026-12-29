# Zigbee OTA (experimental)

The firmware contains an OTA client and a manual GitHub Actions build workflow.
There is no OTA index yet. Do not rely on OTA until updates and recovery have
been tested on hardware.

The initial OTA-capable firmware must be flashed over serial. Check that the
installed bootloader supports rollback and that the partition table matches
`partitions.csv`; do not overwrite existing Zigbee or NVS data when upgrading.
Keep serial recovery available.

The current private test identity is manufacturer `0x1234` and image type
`0x0001` in `main/include/zigbee_ota.hpp`. The manufacturer code is an example,
not an assigned manufacturer identity. Resolve the permanent identity before
distributing firmware. The light endpoint exposes the firmware version in the
standard Basic cluster `SWBuildID` attribute (`0x4000`). Zigbee2MQTT reads it as
the software build ID during device interview; re-interview after flashing if
the previously cached version is shown.

## Builds and releases

Run **Build firmware** from GitHub Actions and select `development` or
`release`. The workflow uses the latest published, non-prerelease GitHub
release as its version base; an existing release is required. For a release,
select `major`, `minor`, or `patch` to increment that component and reset the
less significant components. For example, a patch release after `v1.0.0.0`
is `v1.0.1`. The selected commit is tagged and published with a zip containing
the Zigbee OTA image and Zigbee2MQTT converter. A major release also creates
the branch `release/vMAJOR` at that commit; an existing branch cannot be
reused. Repository settings must allow Actions to write tags and branches.
The release build uses Info as both the default and maximum application log
level, and Info for bootloader logging. Development logging is unchanged.

Development builds use the next patch version with a random four-digit
hexadecimal suffix, for example `1.0.1-a1b2`. The release selection is ignored.
The zip is uploaded as a workflow artifact; no GitHub release is created.
Download the artifact and extract its zip before using either file.
The workflow reserves an increasing OTA sequence number in a tag such as
`development/v1.0.1/1-a1b2`, even if the build subsequently fails. Do not
delete or modify these tags: they prevent OTA version and suffix reuse. After
254 development builds for a patch version, publish a release before building
more. Workflow runs are serialized to protect version allocation; GitHub may
cancel older pending runs when more than one run is waiting.

The Zigbee OTA file version is the ordered 32-bit value
`(MAJOR << 24) | (MINOR << 16) | (PATCH << 8) | OTA_DEVELOPMENT`.
Major, minor and patch are limited to 0-255. `OTA_DEVELOPMENT` is the
development sequence number from 1 to 254, or 255 for a release. The all-ones
OTA value is reserved. OTA updates only accept a strictly higher file version:
for example, `1.0.0` -> `1.0.1-a1b2` (sequence 1) -> `1.0.1-c3d4`
(sequence 2) -> `1.0.1` is valid. The random suffix is an identifier, not the
OTA sequence number.

For local builds, `idf.py -D RGBW_VERSION=1.0.1-a1b2 -D RGBW_DEVELOPMENT_NUMBER=1 build`
sets the build ID and OTA file version. Releases use a three-part version and
development number `0`; the defaults are `1.0.0` and `0`. Choose local
development numbers carefully so they do not conflict with workflow builds.
The build writes the numeric value to `build/rgbw_ota_version.txt`; pass it to
the image builder as `--file-version` so the firmware and OTA header agree.
Reusing an OTA version for different builds prevents updating between them.

Run `cmake -P tests/firmware_version_tests.cmake` to test OTA version ordering
and validation, and `bash tests/workflow_version_tests.sh` to test workflow
version selection.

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
