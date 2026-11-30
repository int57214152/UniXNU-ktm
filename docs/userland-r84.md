# iPadOS lock screen milestone (R84)

R84 boots the original iPadOS 17.7.11 (21H461) userland on ktm and reaches the
lock screen without a passcode prompt. This note records the measured values and
the scope of that result. No photographs, screen recordings, device identifiers or
other personal files are part of this repository; the numbers below are copied
from the checkpoint export described in `usb-log-capture.md`.

## Configuration

- Kernel: prelinked XNU built from the shared SM8750 source plus the device
  patch series, launched from a temporary `boot` image through fastboot.
- Storage: signed read-only OS and SystemOS APFS windows from the original
  installation, plus a volatile 512 MiB APFS Data volume.
- Display: framebuffer inherited from the firmware loader; no native panel
  initialization is involved.
- Checkpoint: continue-mode USB snapshot taken 120 seconds after userland start.

## Observed

| Item | Value |
| --- | --- |
| iPadOS product / build | 17.7.11 / 21H461 |
| Lock screen | shown, no passcode prompt |
| Setup assistant pid | 0 |
| SpringBoard pid / threads | 27 / 54 |
| backboardd pid | 56 |
| lockdownd pid | 70 |
| chronod pid | 93 |
| liveactivitiesd pid / exits | 97 / 0 |
| Retired display frames | 22 |
| Display sleep disabled | yes |
| AppleKeyStore calls | 1571 across 12 distinct selectors |
| APFS data transactions reported through | xid 202 |

Five setup-done and anti-dim preferences were written after the Data mount and
before launchd. The kernel writes them from the prelink payload, so the reduced
setup state does not depend on the setup assistant.

## Scope

- The result covers kernel entry, platform services, storage, framebuffer
  presentation and the OS services listed above.
- The lock screen is a userland frame rendered by SpringBoard, but it is not proof
  of GPU acceleration. The selected component set contains no Adreno
  implementation.
- Backlight control, native panel initialization and a clean-checkout packaging
  run remain unverified.
- Input is not delivered; see `touch-r86.md` for the controller result and the
  decision to pause that work.

## Reproduction outline

The image was booted temporarily with the maintainer's fastboot tooling, which
selects a registered image label, verifies its SHA-256 and starts a one-shot boot:

```
python scripts/test_ktm_fastboot.py enter <label>
python scripts/receive_usb_log.py --stage xnu --reboot --wait 300 --out <dir>
python scripts/test_ktm_fastboot.py boot <label>
```

The tooling lives outside this repository. A clean-checkout packaging run that
reproduces the same image from this repository alone is still required before the
result can be described as reproducible.
