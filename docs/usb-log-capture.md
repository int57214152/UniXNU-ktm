# USB log capture

Updated 2026-11-07. R12 capability probe passed on ktm. R13 completed one
physical USB snapshot transfer to Windows: 20441 bytes, CRC32 a4704e66, then
a second same-boot export: 23909 bytes, CRC32 813d097c. Both passed receipt
acknowledgement and saved-file checks. See [exact evidence](uefi-usb-r13.md).
Advanced Logger QR remains a fallback.

## Observed interfaces

R12 found one UsbfnIo (revision 0x10003) and one UsbDevice (revision 0x10000001).
Both displayed open-information entries show attributes 1/count 2, meaning
BY_HANDLE_PROTOCOL readers in that report. Its formatted logger snapshot
succeeded: 21,622 bytes, CRC32 37C81C14, 256 KiB limit. R12 did not call any
USB controller methods or expose a new USB function to the PC.

## R13 candidate

Tools → USB log export (experimental) captures formatted Advanced Logger lines
before starting a USB2 vendor function. Microsoft OS 1.0 descriptors request
automatic Windows WinUSB binding. The PC receiver in the parent workspace is
`scripts/receive_usb_log.py`; it uses SetupAPI/WinUSB through ctypes with no
external packages or custom driver installation command.

The receiver discovers only the private interface GUID, verifies VID/PID and
firmware version, reads the 32-byte snapshot header, then reads up to 256 KiB
in 4 KiB chunks. It checks length and CRC and saves the log under
`out/logs/usb` before acknowledging receipt. A save failure prevents
acknowledgement. The device exits after the acknowledgement
status stage. Enter/Escape cancels; device polling is limited to 120 seconds.

The function exposes only control IN reads and a CRC receipt acknowledgement.
It has no physical storage, flashing interface or write commands. R13 checks
protocol ownership before acquiring it; it refuses driver/child/exclusive
claims and does not force-disconnect other drivers. Cleanup stops USB before
freeing DMA. A failed stop retains buffers, descriptors and claim, and blocks
another run until reboot.

Private test identity 1209:0001 is not an allocated production identity and
must not be redistributed. USB2 full/high speed is supported by this candidate;
SuperSpeed is deliberately refused. Prefer a USB2 data cable for the first test.
See `uefi-ktm-overlay/Platforms/OnePlus/ktmPkg/Drivers/UsbLogExportDxe/README.md`
in the parent workspace for wire format and cleanup details.

## Verification and limits

Twelve host checks cover descriptor layout, real QR log reconstruction,
256 KiB offsets, bad CRC, malformed headers, truncation and acknowledgement
failure. Windows custom-interface discovery also runs without opening unrelated
devices. R13 subsequently passed one real enumeration/WinUSB/control-transfer/
CRC receipt session, followed by one successful re-entry/export in the same
boot. The second snapshot confirms the first controller-stop succeeded. The
completion message is immediately replaced by menu redraw; it needs a UI fix
in a future candidate. Disconnect behavior remains unverified.

This is a snapshot, not live streaming. It excludes subsequent USB-tool logs,
early SEC framebuffer-only output, and XNU after ExitBootServices. The DXE
RAMdisk consumer repeats the FDT address and initrd results into Advanced Logger.
Android ADB is unavailable during UEFI and cannot be assumed to recover the
previous boot's volatile logger. Keep QR export and video as fallbacks for
USB-enumeration failures or early exceptions.

## Reducing manual capture after R27

R27 confirmed XNU can read UFS, and its result was still collected from
the framebuffer. For successive diagnostic images using the same
validated firmware and handoff, collect the UEFI USB snapshot when
investigating a firmware or handoff regression. A dedicated temporary
diagnostic image can select XNU with an opt-in countdown, skipping the
manual menu path.

Post-handoff text over the existing cable requires an XNU-side USB
device implementation. The stock device tree identifies the controller
as DWC3 at `0x0a600000`. The existing host WinUSB receiver and CRC
framing can be reused for a bounded diagnostic snapshot, once enumeration
and controller ownership work in XNU. A first test should cover a
known milestone message and then the panic path. Very early failures
can still occur before USB is available.

Android's `qcom,ramoops` node uses a dynamically allocated memory
region. A restart-retained address and Android readback are unverified
on ktm. This remains a separate option for logs generated before USB
initialization.

## R28 XNU handoff

The R28 temporary image defaults to XNU after eight seconds. The
XNU diagnostic read the GPT through the shared 512-byte window adapter
across a physical 4 KiB boundary and matched both Android CRCs. It
prepared a 68-byte XNU snapshot with CRC32 `102d13fc`. The kernel
exercised the header, read and receipt requests locally. A WSL
interoperability test passed the same C++ request implementation to the
existing receiver's decoder and matched the device CRC.

DWC3 was readable after ExitBootServices, with `GSNPSID=0x33313130`,
`GCTL=0x00102005` in device mode and `DSTS=0x00d3e9a4` reporting
halted. `DALEPENA` and the event-buffer address, size and count were
zero. Within the scanned group range, stream `0x40` had one match in
slot 2 and `S2CR=0x2` routed it to bank 2. The firmware route for UFS
uses bank 1. USB bank 2 attributes and USB DMA completion remain
unverified. [Linux DWC3 register definitions](https://github.com/torvalds/linux/blob/master/drivers/usb/dwc3/core.h)

The device photo is recorded in `evidence/ktm/r28-screen/` and the
interoperability output is in
`out/host-checks/ktm-ufs-inspect-r28-archive/usb-snapshot-host.log`.
The next test must qualify bank 2 before allocating a controller-owned
event buffer and bringing up EP0 for Windows enumeration. The XNU USB
wire transfer and panic capture are still pending.

## R29 native EP0

R29 adds a polled USB2 control endpoint, WinUSB descriptors and a
CRC-verified receipt for the XNU snapshot. Windows uses
`python scripts/receive_usb_log.py --stage xnu`. The isolated
host fixture passed descriptor, setup, snapshot and receipt checks.
R29 uses an eight-second automatic XNU entry.

The R29 device run reached the 45-second EP0 timeout. The last command
was STARTTRANSFER (`0x6`), but no USB reset, connect or setup event was
observed. The controller halted successfully. Global and context fault
status stayed at `0` and `0x400`, respectively. This does not prove
event DMA completed. The first Windows listener timed out 24 seconds
after fastboot accepted the image, so it did not cover the full test
window. The device's event counters provide the direct connection
failure evidence. See `evidence/ktm/r29-screen/observation.json`.

R30 tests the Qualcomm HS session-valid input while preserving the
controller's device role and SMMU configuration. The code saves and
restores the prior QSCRATCH setting. The receiver should start directly
before `fastboot boot` and stay up through the EP0 polling window.
[Linux Qualcomm DWC3 glue](https://github.com/torvalds/linux/blob/master/drivers/usb/dwc3/dwc3-qcom.c)

R30 passed on device. Windows received and acknowledged the 68-byte
XNU snapshot with CRC32 `f0166967`. The snapshot included the UFS
window test and both expected GPT CRCs. No UEFI export or phone-screen
capture was needed. See `evidence/ktm/r30-xnu-usb/verification.json`.

## Reboot after receipt

R31 accepts a separate opt-in restart request through
`python scripts/receive_usb_log.py --stage xnu --reboot`. The receiver
checks the reboot-capable USB revision, saves and acknowledges the log
and then sends the current session token. XNU accepts it only after the
snapshot receipt status phase. It completes the restart request's status
phase, stops the controller, checks the SMMU fault state and restores
the prior session-valid bits before calling the platform reset path.
Without a valid reboot request within ten seconds of the log receipt,
the diagnostic stops on screen. R30 supports log transfer only.

From the Windows workspace, run `python scripts/test_ktm_usb_reboot.py`
with one authorized ktm in Android and a USB data cable attached. The
script runs the existing preflight, starts the listener before the
temporary boot, verifies the R31 snapshot and both acknowledgements,
and requires the same ADB device to return with a new Android boot ID.
It saves a per-run `verification.json` under `evidence/ktm/r31-xnu-usb/`.

The ktm device tree declares the PSCI SMC conduit and UniXNU
`ArmDTPlatform.cpp` already has an XNU stage-test path using PSCI
`SYSTEM_RESET`. R31 passed one complete hardware cycle: Windows saved
the 68-byte snapshot with CRC32 `460d8917`, received the restart reply,
then saw the same ADB device finish Android startup with a different boot ID.
See `evidence/ktm/r31-xnu-usb/20261112-030217-359452Z/verification.json`.
No phone menu input or partition write was needed. General XNU panic
export and direct reset into fastboot are separate, unverified paths.

Primary references:
- https://learn.microsoft.com/en-us/windows-hardware/drivers/usbcon/automatic-installation-of-winusb
- https://learn.microsoft.com/en-us/windows-hardware/drivers/usbcon/winusb-functions-for-pipe-policy-modification
- https://pid.codes/1209/0001/

## R70 late XNU checkpoint

At the 360-second NETUI checkpoint, R70 sends the same diagnostics to
WinUSB that are available on screen. Start
`python scripts/receive_usb_log.py --stage xnu --wait 480` before the
temporary boot. The Windows receiver checks and saves the payload before
acknowledging it. The device preserves the NETUI text on screen when
the export completes or fails. Passing `--reboot` separately requests
the existing restart after receipt.

The host test passed a 640-byte synthetic NETUI snapshot through the
production C++ EP0 request handler and Python receiver, including CRC
and receipt validation (`3f25c052`). Physical enumeration and capture
at this late boot stage still need device verification. See
`logs/ktm-r70-loader-audit.json`.

R70 did not produce a WinUSB device arrival on the host. Its loader
requests a contiguous 1 GiB physical window. The archived firmware
RAM mapping and Android physical RAM listings both show runs smaller
than 1 GiB below 4 GiB. If this boot's XNU window was above 4 GiB, its
12 KiB DMA allocation could not satisfy the exporter's 32-bit address
limit. The archived ranges are separate observations and the physical
base of this boot has yet to be captured. See
`evidence/ktm/r70-xnu-usb/dma-window-analysis.json`.

The R70 photograph confirms `DMA buffer unavailable` before enumeration.
It does not identify which of the arena eligibility predicates failed.
The displayed SpringBoard stack matches R69 at all 18 recorded unslid
addresses. See `evidence/ktm/r70-screen/screen-observation.json`.

R72 preserves the R71 ChronoServices diagnostics and bounds the DMA
arena to the smaller of the DWC3 master address width and the 36-bit
upstream and output limits of the previously observed SMMUv2 IDR2.
The existing StreamID, bank, route, controller ownership, and
post-transfer fault checks still apply. On screen, `aw` is the DWC3
width, `bits` is the selected bound, `pa` is the arena address, and
`span` is the contiguous length. Physical enumeration and receipt
remain to be verified on Ace 6.

- [Linux DWC3 register definitions](https://github.com/torvalds/linux/blob/master/drivers/usb/dwc3/core.h)
- [Arm SMMUv2 reference, IDR2](https://documentation-service.arm.com/static/5f900d34f86e16515cdc08fb)

R72 passed the late XNU USB transfer on Ace 6. Windows saved a
606-byte NETUI snapshot with CRC32 `3920b467` before sending the
acknowledgement. The capture includes the SpringBoard and chronod
thread stacks and chronod's exit counter. It does not carry the
selected arena address. See `evidence/ktm/r72-xnu-usb/verification.json`.

## R76 startup timeline

R76 keeps the R70-R75 late NETUI checkpoint and raises the USB capture mode
to `ktm-netui-usb=6`. At the 360-second checkpoint the snapshot adds a `TL`
line: the first liveactivitiesd breakpoint time followed by up to four kernel
events, each with pid and the same `mach_absolute_time` ticks (`S` for a
successful keybagd exec, `X` for a keybagd exit). The R75 keybagd thread
stacks are not printed in this mode. Start the receiver before the temporary
boot:

    python scripts/receive_usb_log.py --stage xnu --wait 480

`python scripts/test_ktm_usb_reboot.py --revision 76` also requires the `TL`
line, checks that `seen` matches the printed slots and that event ticks are in
order, and rejects a snapshot without the timeline.

Host-only status: image SHA-256
`4ef076c2cd888981a3540d34dc86c01f1a59f596ec618e700c99ffee5838baf2`, FAT CRC
`121FA767`, prelink input
`33bf00be89305af57abf401b3d6b94e9bfc1b21b12ad225a430ba800988baed0`; the
production ADT, TrustCache and RAMDisk checks pass
(`logs/ktm-r76-loader-audit.json`). An `S` event proves only that keybagd's
exec succeeded, not that the service finished its own initialization, so a
spawn tick before the first breakpoint is necessary but not sufficient to call
the dependency ready.

R76 ran once on Ace 6: a 1101-byte snapshot, CRC32 `1025bbee`, was saved and
acknowledged, the reboot request was acknowledged, and the same phone returned
to Android with a new boot ID. The `TL` line recorded keybagd execs
123,151,207 and 76,288,029 ticks before the first liveactivitiesd breakpoint,
with one clean keybagd exit in between. The breakpoint is the R74/R75
SessionSyncEngine `brk #1` at unslid `0x1c18f64f8`, and the sampled
SpringBoard, chronod main and chronod worker stacks match R75 frame for frame
after removing the slide. So the dependency process was running well before
the failure; R74 already showed the breakpoint follows a nil
`MKBEventsRegister` return. What remains is the keybag Mach service state at
that moment, which this sample does not capture. See
`evidence/ktm/r76-xnu-usb/verification.json` and its `timeline-analysis.json`.
