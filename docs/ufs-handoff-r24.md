# Ace 6 UFS handoff inspection

Android enumerated six LUNs with 4096-byte logical blocks. LUN 0 reports
249102336 blocks. The primary GPT header and entry array passed CRC32 checks
with values `024c25c9` and `0f707ad7`. The live read-only baseline, including
hashes for subsequent XNU readback, is in `logs/ktm-ufs-android-baseline.json`
in the workspace. The target DT places the UFS controller at `0x01d84000` and
assigns stream `0x60` to the apps SMMU at `0x15000000`.

`package/KtmUfsInspect.cpp` uses the SM8750 common register definitions and
the native UFS IOKit match. With `ktm-ufs-inspect=1`, it maps the GCC page as
read-only and checks the power domain and bus clock branches. If they are on,
it reads the UFS capability, version, status, enable and transfer-list
registers. It stops through the framebuffer panic output to capture the
values. The observer issues no SCSI requests, MMIO stores or DMA operations.

From the workspace root in WSL, the build used:

```sh
python3 scripts/build_ktm_ufs_inspect_archive.py
python3 scripts/build_ktm_prelink_host.py --ufs-inspect
python3 scripts/build_ktm_selected_security.py --ufs-inspect
python3 scripts/audit_ktm_pmgr_prelink.py --ufs-inspect
python3 scripts/analyze_ktm_kalloc_policy.py --ufs-inspect
python3 scripts/build_ktm_ram_root.py --ufs-inspect
python3 scripts/audit_ktm_r19_loader.py --ufs-inspect
```

The XNU incremental build identity now includes the UFS selection and
archive digest, so the conditional IOKit table is rebuilt when UFS is
enabled or disabled. Host checks confirmed the matching table in the
prelinked binary and replayed the allocator policy at 31 of 32 slots.
The R23 UEFI, ADT, trust cache and RAM root fixture are reused.

R24 image `out/boot/ktm-ufs-inspect-r24/boot.img` has SHA-256
`b6ca6e6cfa24ce4be20d5fa300a59a8fbf66c7143d968a144db755fc50d12cb3`.
It was temporarily booted with fastboot. The UEFI log export verified
20673 bytes with CRC32 `00CF44AB`, and the firmware reported the expected FAT
CRC32 `95AC43EA`. Evidence is in `evidence/ktm/r24-preentry/`.

The XNU framebuffer reached the intentional `KTM UFS inspect` stop at
`KtmUfsInspect.cpp:73`. The original photo and transcription are in
`evidence/ktm/r24-screen/`.

| Register | Value | Observation |
| --- | --- | --- |
| GDSC / AXI / AHB / AGGRE | `fa22f800` / `08000001` / `88000003` / `08000001` | Power and bus clock checks passed |
| CAP / VER | `d5c7031f` / `00000400` | UFSHCI 4.0 with MCQ capability |
| HCS / HCE | `0000010f` / `00000001` | Device present, UIC and both request lists ready, controller enabled |
| UTRL / DOORBELL / RUN | `00000000:d6093000` / `00000000` / `00000001` | Inherited transfer-list base, run bit set, zero legacy doorbell at sampling |

The next read-only capture should include `REG_UFS_MEM_CFG` to identify
the active queue mode, the task-management list state, and the SMMU
stream match and context for `0x60`. The existing transfer-list address
is a controller register value. Its mapping and ownership are unverified.
XNU block reads and an original APFS root mount remain unverified.

## R25 queue and stream inspection

R25 uses the same temporary boot path with `ktm-ufs-inspect=2`. The
observer reads UFS interrupt status and both legacy request lists. It
reads the UFS memory configuration register when the version and
capability advertise MCQ. The SMMU snapshot includes the global control,
identification and fault registers, the number of stream matching groups
scanned, and the first route matching SID `0x60`. It reads `SCTLR` only
for a unique translation route with a context bank inside the target
MMIO region. It stops on the framebuffer without submitting requests.

Run the seven WSL commands above with `--ufs-inspect 25` in place of
each `--ufs-inspect`, and add `--ufs-inspect 25` to the archive build.
The host checks verified the observer in the prelinked kernel, 31 of 32
kalloc slots, the production loader validators, and FAT readback.
The exact image is `out/boot/ktm-ufs-inspect-r25/boot.img` with SHA-256
`e8af32aa2c3816968d72b6d1700ebc7b8c2984aea74c31a987784fe9b00bf342`
and FAT CRC32 `941D8FE0`. The host audit is `logs/ktm-r25-loader-audit.json`.
R25 was temporarily booted once. The UEFI USB export verified 20673
bytes with CRC32 `098B4660`. The firmware reported the expected FAT CRC32
`941D8FE0`. The USB evidence is in `evidence/ktm/r25-preentry/`.

The photo in `evidence/ktm/r25-screen/` shows the intentional stop.
`MEMCFG=0` confirms single-doorbell mode. The transfer list was running
with an empty doorbell. The task-management list was stopped with an
empty doorbell. `IS=0x400` reports UIC command completion.

The SMMU reported 132 groups and the observer scanned the first 128,
matching the bound used by the reference driver. Slot 1 was the sole
match in that range (`SMR=0x80000060`). `S2CR=0x1` selects translation
context bank 1, with `SCTLR=0x0a9f00e0` (M clear). The snapshot did not
capture the context's CBAR or CBA2R. GFSR was zero at sampling.

A host replay of the pinned SM8750 planner with the photographed
identification and route registers returned `conflicting UFS stream
mapping` at slot 1. The existing compatibility rule for an inherited
bank 0 route does not cover this board's bank 1. Inspect the inherited
context type and addressing and establish a DMA mapping for the XNU
buffer before issuing the first read. The GPT block read remains pending.

## R26 context attributes

R26 keeps the R25 queue and stream snapshot and adds the matched context
bank's `CBAR`, `CBA2R` and `FSR`. It counts valid translation routes
to that bank in the same scanned group range. Register offsets are based
on the register page size and the reported bank geometry. The observer
uses read-only mappings and stops on the framebuffer.

Use the R25 WSL procedure with `--ufs-inspect 26`. The loader audit
verified the exact image, production validators, FAT readback and
31 of 32 kalloc slots. The image is
`out/boot/ktm-ufs-inspect-r26/boot.img`, SHA-256
`70140fe5f905613aa9c27f42ca1959ff6e046250e2a1061b2afb26d5fa2ddba5`,
FAT CRC32 `72D2F0F7`. The host audit is `logs/ktm-r26-loader-audit.json`.
R26 was temporarily booted once. The UEFI USB export verified 20673
bytes with CRC32 `600C82F1`. The firmware reported the expected FAT
CRC32 `72D2F0F7`. USB evidence is in `evidence/ktm/r26-preentry/`.

The XNU screen repeated the R25 queue and routing values and reported
`BANK=1 REFS=1` across the scanned 128 groups. The bank had
`CBAR=0x0001f000` (type 1, stage 1 context with stage 2 bypass),
`CBA2R=0x1` (VA64), and `SCTLR=0x0a9f00e0` (M clear). This is consistent
with an inherited route that passes addresses through without translation.
The snapshot preceded any XNU UFS commands. `FSR=0x400` and `GFSR=0` are
the pre-command baseline. Bit 10 is outside the Linux ARM SMMU context
fault mask, so retain the raw value for comparison. Evidence is in
`evidence/ktm/r26-screen/`. See the
[Linux ARM SMMU register definitions](https://github.com/torvalds/linux/blob/master/drivers/iommu/arm/arm-smmu/arm-smmu.h).

The next probe should check these attributes again and preserve the
inherited SMMU configuration. It should use its own bounded UFS DMA
buffer and transfer list after verifying the legacy queues are idle.
Validate transport and capacity before comparing LUN 0 GPT CRCs with
the Android baseline. End-to-end DMA and block I/O are still unverified.

## R27 LUN 0 GPT read

The R27 candidate checks the R26 stream, context and idle queues before
starting DMA. It retains the firmware SMMU settings and uses a bounded,
page-aligned physical arena owned by XNU. The native legacy queue and
command helpers come from the pinned Pagani drivers. The controller uses
the XNU transfer list and may wake the link or device. The media command
path is compiled read-only. The timeout path quarantines the arena.

The probe checks transport completion and confirms 249102336 blocks of
4096 bytes on LUN 0. It reads only LBA 1 and 2 for the GPT comparison,
validates geometry and recomputes both CRCs. It reports PASS only after
checking the Android CRCs, stopping the transfer list and comparing the
SMMU fault registers. Expected CRC32 values are `024c25c9` for the
header and `0f707ad7` for the entries.

Use the WSL procedure above with `--ufs-inspect 27`. The existing
`RootCommands` fixture passed in SM8750 read-only mode, and the
`TransferPoll` fixture passed. The host loader audit and FAT readback
passed for `out/boot/ktm-ufs-inspect-r27/boot.img`, SHA-256
`ebb5a124c6ee5f1de9216268979d3358fa3debc4c6485a16482abe9411eb2612`,
FAT CRC32 `50A2C802`. The host audit is `logs/ktm-r27-loader-audit.json`.
Fastboot temporarily booted R27 once. Windows saved the 20673-byte
UEFI snapshot with CRC32 `3F5F351D`, and the firmware reported the
expected FAT CRC32 `50A2C802`. The XNU framebuffer reported
`KTM R27 UFS GPT: PASS`. The capacity was 249102336 blocks of 4096
bytes. Both the stored and recomputed GPT header and entry-array CRCs
matched Android. GFSR stayed zero and FSR stayed `0x400`. The transfer
list was stopped before the success marker. Evidence is in
`evidence/ktm/r27-preentry/` and `evidence/ktm/r27-screen/`.
This verifies read-only UFS transport through the inherited SMMU route.
APFS mounting and original userspace remain unverified.

## R28 bounded window read

R28 used the shared `RootWindowRead.h` to read seven 512-byte sectors,
then nine sectors starting at sector seven within an 8192-byte window
on LUN 0. The latter request crosses the physical 4096-byte boundary.
The window was bounded to LBA 1 and 2. Both CRCs and the SMMU baseline
matched R27 on device. This exercises the window reader used by the
block-device publication path. IOMedia publication and mounting
remain unverified.

Use the WSL procedure above with `--ufs-inspect 28`. The image is
`out/boot/ktm-ufs-inspect-r28/boot.img`, SHA-256
`b3fc76df02b135f6c5ebfa459db5a5587cf79ebd91edfc0079b24be720c20c26`.
Its host-verified FAT CRC32 is `71B66BBD`. The device result is in
`evidence/ktm/r28-screen/observation.json`.
