# KtmTouch

ktm (OnePlus Ace 6, PLQ110, SM8750) touchscreen bring-up, ported from the
PaganiInput reference driver (OnePlus 13T, same QUPV3_1 S4 GENI SPI, same
GPIO161 reset / GPIO162 attention wiring).

## Hardware

| Item | Value | Source |
| --- | --- | --- |
| Controller | Synaptics S3910 (`synaptics-tcm`) | live DTB `/soc/synaptics@0` |
| Bus | QUPV3_1 GENI SPI, SE `0xa90000`, wrapper `0xac0000` | live DTB `spi@a90000` |
| SPI mode / rate | 0 / 19 MHz, CS delay 50, word delay 0 | live DTB + DT overlay |
| Attention | GPIO162, edge | live DTB `irq-gpio` |
| Reset | GPIO161, 10 ms | live DTB `pinctrl` + vendor module |
| VDDI | `ldob4` 1.8 V | live DTB `power,vddi-supply` → `pm_humu_l4` |
| VDD | `ldob9` 3.0 V | live DTB `vdd-supply` → `pm_humu_l9` |
| Resolution | 20352 × 44800 | live DTB `device,resolution` |
| SMMU | none on the SPI node (FIFO/PIO path) | live DTB `spi@a90000` |

## Contents

- `KtmTouchBoard.h` - ktm board parameters (above).
- `S3910.c/.h` - TouchComm v1/v2 protocol, CRC, frame decode, HID report build.
  Taken from `reference-pagani-drivers/drivers/PaganiInput` (BSD-2-Clause-Patent).
- `HidEvents.h`, `Reports.h`, `Mapping.h` - HID descriptor/event helpers, same source.
- `LICENSE.HID` - notice carried by the HID descriptor helpers.

## Remaining work

1. `KtmTouch.cpp` - IOHIDDevice subclass: board pin setup, RPMh rails
   (`rpmh_vrm_address` on the cmd-db for `ldob4`/`ldob9`), GENI SPI bus callbacks
   for `struct s3910_bus`, attention polling, `handleReport` dispatch.
2. Build integration: `component:QcomGeniSpi`, the Sm8750Platform kit
   (`Rpmh.h`, `PeripheralIO.h`), and the qualified original `IOHIDDevice` ABI
   header (the PaganiInput build generates it from the 21H461 kernelcache).
3. Host checks, then one authorized temporary boot with the touch probe reporting
   into the boot checkpoint before enabling real HID reports.

Do not flash this device; the port only ever uses temporary `fastboot boot`.
