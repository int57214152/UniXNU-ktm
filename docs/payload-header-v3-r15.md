# R15 boot-header v3 candidate

2026-11-07. Built, unpack-verified and device-tested: custom FAT handoff,
owned-copy publication and external configuration loading all passed.

The R14 runtime rejected the unchanged vendor initrd because it lacked the
custom FAT envelope. Current init_boot_b still matches the captured image.
In the captured ABL PE, RVA 6f48..6f58 reads boot-header offset 0x28 and stores
the version in BootInfo+458. At 6ffc..7004 a comparison with 4 branches away for
lower versions; 7008..701c otherwise requests `init_boot`. This is direct
binary evidence for a specific v4 path, not a promise that v3 will load the FAT.

ABL image SHA256: `8d03683db45a2f066c24621759d3639bb71a6364a397fca4d7253b2c6028a8e8`.
Extracted LinuxLoader PE SHA256:
`7eb59d9baa545bcc69f4eeae6fad30427bcb4815588b9ff931af619412609625`.
Parent-workspace evidence: `logs/ktm-abl-handoff-strings.json`,
`logs/ktm-abl-selected-xrefs.json` and `logs/ktm-abl-disassembly.txt`.
These are read-only analysis of local captured inputs; ABL was not patched.

## Exact controlled change

`scripts/build_ktm_header3_probe.py` reuses the R14 immutable FD and exact
generic ramdisk. Only the boot header format changes from v4 to v3:

- Header size 1584 → 1580 at offset 20.
- Header version 4 → 3 at offset 40.
- v4 signature-size field (4096) disappears at offset 1580.
- The 4096-byte all-zero v4 signature placeholder tail is absent.

The builder verifies every byte of the kernel and generic ramdisk remains
identical, including shim, FD, appended DTB, FAT envelope and FAT contents. The
shared unpack verifier passes. There is no additional firmware compilation or
change to reservations, SEC, MMIO, vendor PEs, menu entries or USB transport.

Boot image: 70279168 bytes, SHA256
`bc81f295bba865f3728df4b8cb1c8a6b072f647730ba071f79ded6bf1177f396`.
FD remains `d1cfdccc034e3f8e56e432a1d7977ec4b06a95fc20e22a444576938e38e60c6b`.
Folder: `out/boot/ktm-payload-header-v3-r15/` in the parent workspace.

## Device checkpoint

After fresh Android input preflight and user readiness, temporarily boot once.
The external menu still says **KTM R14 payload found - Tools**, intentionally:
retaining its exact bytes keeps this a header-only comparison. Export USB logs
from that menu, or from fallback Tools if it is absent. Expected evidence is
changed initrd size plus envelope offset/CRC, copied BlockIo Success and loaded
external configuration. If the bootloader rejects v3, preserve its error and
restore Android; do not repeat automatically. No XNU entry is enabled here.

## Device result

Exact-image temporary boot was accepted in 2.008 seconds after fresh identity,
active-firmware, slot b/unlocked/non-userspace and image-hash checks. USB snapshot
`ktm-uefi-usb-20261107-123335-000000003d92837d.log` is 20673 bytes, CRC32
`8d5521ec`, SHA256
`b03eb037d77ebab60e338e9ee8520527a039ac785e7a8679669a10457b25df98`.
The receiver acknowledgement and independent saved-file checks passed.

Observed FDT: B2B59000, 1411908 bytes. Combined initrd: B2D5A000..B7FFE47D.
Both passed live reserved-ownership checks. Envelope offset 12A443D equals the
captured vendor ramdisk size, 19547197 bytes. FAT begins at the unaligned address
B3FFE47D, and the owned copy is CEB05000, 67108864 bytes. Source/copy CRC
A55551B0 matches the host-built FAT. Owned BlockIo and payload publication
returned Success. UniXNU loaded `\EFI\UniXNU\unixnu.toml` and showed its two
entries with no countdown; the user entered Tools and exported this snapshot.

This verifies the v3 payload-discovery path on this exact device/firmware. The
user has restored Android. XNU remains unstarted; no storage, root or userland
result is implied. Raw receipt/evidence is in the parent workspace under
`evidence/ktm/r15-usb-export/` and the R15 exact-image device-test JSON.
