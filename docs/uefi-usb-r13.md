# R13 USB snapshot receipt

2026-11-07, OnePlus Ace 6 PLQ110 / ktm / SM8750. Android preflight matched
PLQ110_17.0.0.104(CN01), slot b, all five captured firmware hashes, and the
bound device identity. Bootloader reported sun, slot b, unlocked yes,
is-userspace no. No flash/erase/set_active command was used.

## Exact candidate

- Boot image: 3,170,304 bytes, SHA256
  `6760d251aa6558ed0fee341ccfe5e3726ec0e0d7e4b81d95ecbc5107b07c30b5`.
- FD SHA256: `8b0b7fe63dc297e5af1439fe07fb91699ac4d006ffb23ce501815574c3c486a5`.
- Exporter PE SHA256: `f671ae85e369905ff3bbe3d98423eb3980b805ebd38d5bae5f97d4986f50cade`.
- Mu base: `6b3d90b79e191e08171bfedd3980234a7e49d340`, with hashed local
  ktm overlays; this is not a clean upstream revision.
- Exporter C SHA256: `8859de0eeb074049559b708e2fa2912e229d9b9a934902a6b2c59252c48dd8fe`.

Local source snapshot and build receipts are archived in the parent workspace
under `out/boot/ktm-usb-log-export-r13/source-snapshot/`.

## Reproduction and observation

PC receiver: `python -u scripts/receive_usb_log.py --wait 300`.
Device commands, sequentially after fresh Android preflight:
`python scripts/test_ktm_fastboot.py enter ktm-usb-log-export-r13`, then
`python scripts/test_ktm_fastboot.py boot ktm-usb-log-export-r13`.
Sending and Booting were OKAY; fastboot completed in 0.426 seconds.
User selected Tools → USB log export (experimental).

Windows discovered the custom WinUSB interface, opened it, verified the USB
identity, read the complete header and snapshot, validated the CRC, and received
the expected DONE+CRC acknowledgement. Receiver exited 0. Independent reread
of the saved file confirmed length, CRC32 and SHA256:

- File: `ktm-uefi-usb-20261107-114829-0000000025f7accc.log`.
- Session: `0000000025f7accc`.
- Length: **20441 bytes**.
- CRC32: **a4704e66**.
- SHA256: `51863832b69f51bf19f8f1a01094402f360d8769605530acf1364f8e8951a16d`.

Raw log and JSON are in the parent workspace's `out/logs/usb/`. Receiver
transcript: `logs/ktm-r13-usb-receiver.txt`. Exact-image/preflight receipt:
`out/boot/ktm-usb-log-export-r13/first-device-test.json`.

The received log includes FDT at B6828000 (1411196 bytes), initrd
B6A29000–B7FFEB18, rounded size 15D5C00, RAMdisk BlockIo Success, UniXNU
StartImage and built-in menu/Tools entry. The addresses are observed inputs,
not proof of reserved ownership. It contains no custom XNU payload boot.

## Second export in the same boot

The user selected the exporter again without rebooting. The second PC receiver
completed successfully, exited 0 and received the expected acknowledgement:

- File: `ktm-uefi-usb-20261107-115426-000000018c85bb31.log`.
- Length: **23909 bytes**; CRC32 **813d097c**.
- SHA256: `9fb824f3a8c336060b1ce48a1b6fab7664076149530338d163182d2720779d0c`.
- Independent saved-file length/CRC/SHA checks passed.
- This snapshot includes the first export's `StartController=Success`,
  `Configure=Success`, bus speed 3 (USB2 high speed), full read/CRC ACK sequence,
  and `Stop=Success requested_bytes=20441 result=Success`.

The user saw no persistent completion message. Source inspection explains this:
`UniXNULib/Menu.c` calls the plugin, ignores its return value, then immediately
calls `UniXNUMenuRun` again. The redraw replaces the tool's final DrawStatus.
This is a presentation issue, not a failed first transfer or controller stop.
Preserve the outcome in the menu on a future candidate; R13 remains unchanged.

## Scope

Two physical USB snapshot transfers in one boot are verified. The first
controller stop succeeded and the tool could be re-entered. The second stop is
not captured in its own snapshot. Disconnect recovery, SuperSpeed, real-time
output, SEC-only output and XNU USB logging are not verified. Each snapshot
predates that run's USB start; a later snapshot includes preceding tool logs.
No extra boot test is implied by these results. See
[capture design](usb-log-capture.md).
