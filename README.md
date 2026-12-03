# UniXNU ktm — OnePlus Ace 6 / PLQ110

Device port for the OnePlus Ace 6 (ktm, PLQ110, SM8750). The port boots the
original iPadOS 17.7.11 (21H461) userland from a temporary fastboot image and
reaches the lock screen. Touch input is not delivered; that work is paused.

The packaging inputs are listed in the porting record. The images used for the
results below were produced with the maintainer's local toolchain; a
clean-checkout packaging run from this repository alone is the next
repository-level task.

## Current results

| Area | Result |
| --- | --- |
| Firmware | UniXNU UEFI menu boots and loads payloads ([uefi](docs/uefi.md)) |
| XNU entry | Kernel reaches userland; lockdown and SpringBoard run |
| Storage | Signed read-only OS and SystemOS APFS windows, plus a volatile 512 MiB Data volume ([ufs handoff](docs/ufs-handoff.md), [userland](docs/userland.md)) |
| Display | Framebuffer inherited from the loader; SpringBoard presents the lock screen ([userland](docs/userland.md)) |
| OS services | launchd early boot, AppleKeyStore, lockdownd, chronod and liveactivitiesd running ([userland](docs/userland.md)) |
| Input | Touch controller protocol works; contacts are not delivered ([touch](docs/touch.md)) |
| USB diagnostics | Snapshot export with CRC and reboot acknowledgement ([usb-log-capture.md](docs/usb-log-capture.md)) |

The lock screen is reached without a passcode prompt and with the setup
assistant inactive. The checkpoint export behind that result is recorded in
`docs/userland.md`; no photographs, recordings, device identifiers or other
personal files are included in this repository or linked from it.

## Inputs and limits

- Runtime device tree and the A/B boot and firmware partitions were read from the
 device. Saved partition copies match their recorded SHA-256 values.
- Raw images, complete runtime device trees and device identifiers remain outside
 this directory. `docs/hardware-summary.json` contains selected non-identifying
 facts.
- The shared SM8750 source is pinned in `feeds.toml`. Its CPU and GIC topology
 matches the observed platform.
- `dts/ktm.dts` describes an observed contiguous RAM tuple as a host candidate.
 It does not prove that a custom UEFI can allocate or hand over that range.
- GPU, Wi-Fi, Bluetooth, baseband, audio, battery reporting and CPU frequency
 control are not implemented. Backlight control and native panel initialization
 are not implemented.
- Storage persistence across reboot is unverified; the Data volume used for
 is volatile.

## Host checks

With UniXNU and the pinned SoC checkout available in WSL:

```sh
dtc -I dts -O dtb -i "$HOME/unixnu-workspace/reference-sm8750/dts" \
 -o /tmp/ktm-hardware.dtb dts/ktm.dts
python3 "$HOME/unixnu-workspace/UniXNU/scripts/porting-record.py" check --device.
```

See `porting.toml`, `docs/hardware.md`, and the official guide:
https://unixnu.com/zh/porting/steps
