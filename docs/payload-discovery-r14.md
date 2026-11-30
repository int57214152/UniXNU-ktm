# R14 real FAT payload discovery candidate

2026-11-07. Host-built and device-tested once. Reserved-range checks passed,
but FAT was not handed over in the initrd. See the device result below.

## Exact artifacts

- Boot image: 70283264 bytes, SHA256
  `3aac66f411a9299c27dd8e5f9ce670763ad054366ce84f6cddd0a1be5ccd2fd8`.
- FD: `d1cfdccc034e3f8e56e432a1d7977ec4b06a95fc20e22a444576938e38e60c6b`.
- FAT: 67108864 bytes, SHA256
  `ace403950c532eb4d1f57d3b0f192b771d44bc2dff51440c4ca4634472610558`.
- FAT CRC32: `a55551b0`; generic ramdisk has a 64-byte KTM envelope plus FAT.
- Kernel: `75052e413dc1e4206eac4b3ec77eeff202dd271f01db8f63819828189abaab3b`.
- ADT: `269a3b8df8fb7229280c1a7f175a4fc536f8ae8cd33e21206bc92048efd13337`.

Inputs remain pinned to UniXNU c1ecc5b74c9dc4ced13bcfbd81a2c3998025a5e5,
Mu 6b3d90b79e191e08171bfedd3980234a7e49d340 and SM8750
669bceeaadc298e085f33d393c941eaca9e2c08c, with explicit hashed local overlays.
The board.example guard remains true. No IPSW/root/Data image was added.

## Why the handoff needs an adapter

The precise R13 USB log places FDT B6828000+1411196 and initrd
B6A29000..B7FFEB18 inside the factory A8000000..B8000000 Kernel reservation.
DXE heap is BE360000..D8000000, so those observed ranges do not overlap it.
This corrects the earlier unresolved concern based on video-only evidence.
The new candidate must validate its own live EFI ownership before reading.

The boot image's generic ramdisk was empty in R13, yet the firmware received
about 22 MiB of initrd. Android bootloaders load vendor fragments before the
generic ramdisk, so a FAT added to the boot image need not be at the beginning
of that combined memory range. R14 uses a bounded, CRC-checked envelope to
locate its own FAT after any prefix and before possible bootconfig. This is a
board adapter, not a change to the documented common FAT format.

The board-owned KtmRamDiskDxe validates factory Kernel bounds plus current
EfiReservedMemoryType coverage; copies the FDT for parsing; checks source
extent/header/payload CRC; copies only FAT into owned BootServicesData pages;
and publishes read-only BlockIo after verifying the copied CRC. It rejects
unknown ownership and does not add guessed memory reservations or change SEC.

R14 also applies a reversible Tools menu patch that retains the last plugin
title/result in Ui.Notice across menu redraw. R13's proven USB exporter PE and
the four own-device vendor compatibility PE hashes remain unchanged.

## Host verification

`scripts/prepare_ktm_payload_firmware.py` stages the board code and Tools patch.
`scripts/build_ktm_firmware_host.py` compiles it in WSL with no downloads.
`scripts/verify_ktm_patched_fv.py`, `verify_ktm_usb_export.py` and
`verify_ktm_payload_fv.py` check final extracted PEs, source hashes and patch
receipts. The temporary patches are reversed after building.

Seven tests in `scripts/test_ktm_payload.py` compile the actual C range/header
policy and check unsigned-overflow cases, R13 ranges, invalid headers, CRCs,
truncation, duplicate envelopes and misaligned vendor prefixes/bootconfig tails.
`scripts/build_ktm_payload_probe.py` uses the shared mtools writer, extracts all
three FAT files and checks their exact hashes, wraps the volume, then uses the
shared boot-image builder and unpack/readback verifier. These host tests do not
establish actual ABL concatenation or firmware FAT discovery on this phone.

## Device checkpoint

The external configuration contains only two actions: `KTM R14 payload found -
Tools` and `Return to firmware`. With working input it has no countdown. Kernel
and ADT are staged as files but **no XNU entry exists**, so this test cannot
intentionally select XNU from its own menu. The built-in menu remains a fallback
if payload discovery fails.

After fresh Android identity/input preflight, temporarily boot the exact R14
image. Observe the distinctive menu label, enter its Tools action and use the
existing USB export. Required evidence: reserved FDT/initrd checks; envelope
offset and expected FAT size/CRC; copied BlockIo Success; loaded external config
and distinctive menu. If refused, capture the rejection through USB; do not
relax range checks from a guessed address. The following milestone will enable
the XNU entry after payload discovery and loader allocation are qualified.

All artifacts/receipts are in the parent workspace under
`out/boot/ktm-payload-discovery-r14/`, `logs/ktm-r14-source-stage.json` and
`logs/ktm-r14-fv-verification.json`.

## Device result

Exact-image temporary boot completed in 2.020 seconds after matching current
Android inputs, identity, slot b, unlocked yes and non-userspace fastboot.
The user saw the old built-in menu and exported USB diagnostics successfully.
No flash/erase/set_active was used. The user subsequently restored Android.

USB snapshot `ktm-uefi-usb-20261107-121617-00000000428b1945.log` is 20631 bytes,
CRC32 `867e9742`, SHA256
`d28636b22eed102c0866130b7482db82cb9c7f819172350652952a6d42479a6c`.
Receiver acknowledgement and independent saved-file verification passed.

The log confirms reserved FDT B6828000 and combined initrd
B6A29000..B7FFEB18. It reports `payload envelope=Not Found`, refuses to publish
the vendor initrd as FAT, and falls back to the built-in configuration. This
proves the live input range checks and safe refusal, not FAT copying/mounting.
The initrd range is unchanged from R13 despite a nonzero 64 MiB generic input.

Current init_boot_b SHA matches the original capture. Offline indexing of the
own ABL PE found header-version extraction at RVA 6f48..6f58, then the
`version >= 4` guard at 6ffc..7004 before the `init_boot` request at 7008..701c.
This supports testing a v3 header to avoid that specific branch. It does not
establish that v3 will deliver this FAT; R15 tests that hypothesis separately.
See [R15 candidate](payload-header-v3-r15.md).
