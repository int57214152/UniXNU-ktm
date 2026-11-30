# Touch controller investigation (R86)

This note records what the port established about the ktm touch controller and
why touch input is not delivered. It is background for the `input` area of
`porting.toml`; no photographs or personal files are part of this repository.

## Hardware

- Synaptics S3910 behind QUPV3_1 GENI SPI (serial engine 0xa90000, wrapper
  0xac0000). Reset on TLMM gpio161, attention on TLMM gpio162.
- Reported product string: `S3910VA0A0-15.20`.
- Application info reports a 128-byte touch report configuration and touch
  limits of 12719 x 27999.
- The vendor device tree switches the analogue rail with PM8550VE_I gpio3
  through the pinctrl state `ts_avdd_on`.

## What works

- GENI SPI transfers in both directions, including 2048-byte reads.
- TouchComm v1 command exchange: identify, application info, configuration read,
  dynamic-config read and write, report enable and disable, all acknowledged.
- The controller returns its stored 128-byte report configuration, which decodes
  as a 31-byte gesture prefix followed by 12-byte contact records: index (4 bits),
  classification (4 bits), x (16), y (16), x width (12), y width (12), grip (32).
- A replacement compact configuration (`18 08 01 06 08 07 08 08 10 09 10 03 00`)
  is accepted and reads back byte for byte, so a 6-byte contact layout can be
  programmed when needed.

## What does not work

- On-controller LBP touch reporting never produces a report. The full sequence
  succeeds: reports 0x23 and 0x11 disabled, dynamic config key 0x11 set to 2,
  configuration written and verified, report 0x11 enabled, and about 2700 polling
  reads over 20 seconds return only empty messages. Adding exit-deep-sleep,
  disable-doze and disable-HSYNC does not change the result.
- HBP mode does stream data, but each active frame is 1760 bytes, which is exactly
  a 44 by 40 sensor image, one byte per node. Across 20 frames only the frame
  counter, a timestamp byte, one state byte and one further byte change; no field
  tracks the finger position. Turning those frames into contacts requires the
  vendor userspace algorithm, which is not available.
- The kernel side of the vendor driver parses touch points only when the userspace
  HAL has not opened the character device, that is only in LBP mode. In HBP mode
  it forwards raw frames to userspace. Since LBP produces no reports, the kernel
  parser has nothing to consume.

## Analogue rail

The PM8550VE_I gpio3 state differs between the running Android system and a
custom boot: the working system reads mode 0x01 and output control 0x02, while a
custom boot reads the default pattern for both used and unused pins. Configuring
that pin needs an SPMI write through the arbiter read/write channel window, and
every access to that window from the ported kernel faults with a synchronous
external abort, including reads. The observer window is readable, the channel
window is not. Carrying the Android state across a reboot is not possible because
the pin returns to its default state during the boot chain.

## Decision

Touch adaptation is paused as of 2026-11-30. The remaining routes are:

- reproduce the vendor userspace frame algorithm, which is out of scope without
  the HAL source; or
- find a way to write the PMIC pin or to make the controller emit LBP reports,
  both of which need information the current environment cannot obtain.

The digitizer, coordinates, multitouch identifiers and release events are not
delivered. Button input was not part of this work.
