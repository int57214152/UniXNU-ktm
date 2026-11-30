# KTM UEFI menu milestone — R10

Device: OnePlus Ace 6 / PLQ110 / ktm / SM8750, Android
PLQ110_17.0.0.104(CN01), active slot b. Observed 2026-11-05.

The user's video IMG_1981.MOV shows the UniXNU 0.1.0 built-in menu. Selection
moves from Restart to Power off with the volume keys. The user subsequently
confirmed entering Tools and seeing logs or a QR code with the power key.
Advanced Logger export was later recovered from all 29 QR pages. Per-frame,
envelope and log CRC checks pass; the 20181-byte log confirms BDS StartImage,
1272x2800 menu configuration, input availability and later Tools operations.
Log SHA-256: ce7341683f34934f07dcc6eb8a6993ec7a5eb49fcc95885c0aab511b9628cf40.
Local data and the page-level receipt are in `evidence/ktm/r10-qr-video/` in the
parent workspace. The firmware RTC filename is not the acquisition date.

## Exact candidate

| Item | Value |
| --- | --- |
| Main source base | c1ecc5b74c9dc4ced13bcfbd81a2c3998025a5e5 |
| Mu source base | 6b3d90b79e191e08171bfedd3980234a7e49d340 |
| Mu_Basecore | 42d6d889f7c1f27e3226b44074b8a0ffe21cd988 |
| boot.img SHA-256 | 57497630b1c69b64d01cb39d6c1f2f4bc1090aa6fd6a4e29a6a3a13d9e4b2383 |
| FD SHA-256 | 618c3736a1dc3ff49b882a607894a7039b68d88c375409f68a841316aa2e5606 |
| Image size | 3162112 bytes |
| Video SHA-256 | c7d880c3e5bcdbf261b9d842b41474aae5b8abdcfa81511ddccd708e3c2bf074 |

The base revisions alone do not identify the complete local candidate. The
workspace retains board sources, exact diagnostic patch snapshots, vendor
patch receipts and hashes. No published device revision is claimed.

Local evidence outside this device draft:

- `out/boot/ktm-uefi-nosd-r10/`: boot.img, probe.json, first-device-test.json,
  source-patches with the exact source patch snapshots and board boot hook.
- `logs/ktm-firmware-host/result.json` at R10 build time, and
  `logs/r10-diagnostic-fv-verification.json`: build and extracted-PE verification.
- `evidence/ktm/r10-video/`: source video receipt, frames and milestone analysis.
- `uefi-ktm-overlay/`: board source snapshot; `scripts/` contains reproducible
  input audit, local binary adaptation, build, readback and test helpers.

These inputs remain private local artifacts, including proprietary firmware.

## Reproduction and result

Linux builds use WSL Ubuntu-24.04 and the pinned dependencies/toolchain. Build
with the workspace `scripts/build_ktm_firmware_host.py`, verify the extracted
firmware, then `scripts/build_ktm_menu_probe.py ktm-uefi-nosd-r10`. These helpers
construct a menu-only diagnostic image independently of the guarded XNU build.

Windows device sequence:

```
python scripts/preflight_ktm_device.py
python scripts/test_ktm_fastboot.py enter ktm-uefi-nosd-r10
python scripts/test_ktm_fastboot.py boot ktm-uefi-nosd-r10
```

Each step must finish successfully before the next. Android firmware hashes,
bound device identity, slot b, product sun, unlocked state and exact image hash
passed. Sending/Booting returned OKAY, total 0.425 seconds. Only temporary boot
was performed; no flash/erase/set_active operation was used.

On screen, R10 reports optional SD initialization skipped, after-console
returned and BDS continued. The built-in menu has Return to firmware, Restart,
Power off and Tools. `no boot entry found` is expected for this image: it has
no XNU payload or root volume. Log output currently overlaps the UI.

## Changes that enabled this milestone

Target CPU_Vectors configuration was restored and the configuration bridge
verified. The device's own SPMI/PMIC, UFS and charger PEs carry reviewed
compatibility edits. R9 isolated the final startup stop to the optional SD
initialization event; the target runtime DT has SD host status `disabled` and
UFS status `ok`. The KTM-specific after-console hook skips that event while
retaining USB and RFS hooks. This establishes the startup path, not a diagnosis
of the exact failing SD event callback.

## Limits and next step

The result verifies a UEFI menu and physical menu input only. XNU entry, ADT
memory handoff, payload FAT volume, root storage, touch, display power, GPU,
network and OS charging remain unverified. The picture is readable; exact GOP
stride/format and long-duration scanout have not been separately qualified.
The board is a real device configuration; the packaging inputs are listed in the porting record.

With the Advanced Logger export captured and decoded, resolve the single-core
kernel profile, component/patch dependencies, memory ownership and ADT inputs
before creating the first XNU payload candidate.
