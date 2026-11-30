# R16 first CPU0 XNU entry candidate

2026-11-07. Device reached XNU early VM initialization and stopped at the fixed
kalloc zone-count assertion. UEFI handoff and single-core kernel entry passed.

R15 verified the full reserved-source → envelope → owned FAT → external config
chain. R16 retains that exact firmware FD and v3 boot packaging. It replaces the
action-only payload with an explicitly selected XNU entry; default remains exit
and the working-input menu has no countdown. The board.example guard stays true.

## Exact artifacts and scope

- Boot image: 70279168 bytes, SHA256
  `2c7b785e9c7da0a7f1e1fefb1544e1f95a3eb53d2b3e83cae06a77a5655ff005`.
- FD, unchanged from R14/R15:
  `d1cfdccc034e3f8e56e432a1d7977ec4b06a95fc20e22a444576938e38e60c6b`.
- Diagnostic kernel SHA256:
  `a3cf92bfd94193764b6568922481da1bef52f769591f9454ea2b105ee7df0d5e`.
- Audited ADT, unchanged:
  `269a3b8df8fb7229280c1a7f175a4fc536f8ae8cd33e21206bc92048efd13337`.
- Kernel arguments: `-v serial=0 cpus=1`.
- No root/Data image, original kernelcache kext closure, native UFS, GPU or
  board PMGR operations are enabled. This tests entry, not a complete OS.

The immutable raw CPU0 kernel remains unchanged. The existing UniXNU entry
probe tool patches only a copy: blue at kernel entry, magenta immediately before
the MMU-enable instruction, and panic text rendering. It finds the target
kernel's entry/symbols, checks the instruction sequence and requires empty cave
padding. No reset probe is installed. A magenta bar alone does not prove that
the following MMU-enable instruction completed.

After the final diagnostic text changes, the normal source-corecrypto POST HMAC
field is recomputed using the pinned sealing tool. Independent HMAC calculation
matches. Runtime selftests are still required and are not disabled. Independent
comparison confirms all 2348 changed bytes are inside text or that HMAC field;
Mach-O header/load commands remain identical to the previously audited kernel.

## Loader ownership and host checks

The pinned DarwinBoot requests a real conventional-memory run using
AllocatePages(AllocateAddress, EfiLoaderCode), checks capacity, copies the kernel,
ADT and arguments into it, then exits boot services. It does not treat the ADT's
5 GiB DRAM tuple as an allocation guarantee. Successful allocation and actual
XNU mapping remain device checkpoints; allocation failure must stay a failure.

`scripts/build_ktm_xnu_entry_probe.py` uses the existing probe/seal tools and
shared FAT/boot builders. Every FAT file is extracted and hash-checked; envelope
decoding and boot v3/gzip/shim/FD/DTB/ramdisk unpack verification pass. Source
revisions remain those in [CPU0 preparation](xnu-entry-preparation.md).
Receipts and logs are under the parent workspace's `out/boot/ktm-xnu-entry-r16/`.

## Device checkpoint

Temporarily boot after fresh Android preflight and recording readiness. First
export a UEFI USB snapshot through Tools. Then return to the main menu and
select **KTM R16 CPU0 XNU entry** while recording. Capture loader allocation,
command line, physical entry/args/window, green handoff bar, blue/magenta kernel
probes, panic text or reset. A green bar is loader progress, not proof of kernel
execution. Kernel entry/panic cannot be recovered through the current UEFI USB
snapshot exporter after ExitBootServices; retain video.

If DarwinBoot returns an error before leaving UEFI, export USB again and record
the screen. Do not automatically retry a kernel entry. Restore Android after
preserving the result. No partition writes are needed for this test.

## Current device evidence

Fresh device/input/hash and bootloader checks passed. Temporary fastboot boot
completed in 2.007 seconds. Pre-entry USB snapshot is 20673 bytes, CRC a44f5559,
SHA256 `29b8c9f605984ea82da9a8348e732cae71c2081a30bc6efd7add6303c15ced42`;
acknowledgement and independent saved-file verification passed.
Reserved source checks, FAT source/copy CRC AE0BCEE2, owned BlockIo and external
configuration loading succeeded. The log confirms three entries, default exit
and timeout -1. User then selected the manual XNU entry and supplied
IMG_1989_still.jpeg. The photo shows the green/blue bands and a kernel panic:
`kalloc.c:1779 n_zones_sig + n_zones_type + 1 <= 32`.

The exact-kernel frame resolution is panic_with_data →
kalloc_type_create_zones_fixed → kalloc_init → kernel_startup_initialize_upto →
vm_mem_bootstrap → kernel_bootstrap → arm_init. This confirms execution through
kernel entry and MMU bootstrap into C memory initialization. It does not qualify
timer/GIC takeover, root, userland or runtime crypto POST completion.

Photo SHA256: `0dc74d71ec50a3417ecb00b3844a194ac7021cb066d3e708ab4c29d94fce6161`.
Parent workspace: `evidence/ktm/r16-panic/source.jpeg`, `panic.json` and
`scripts/symbolicate_ktm_r16_panic.py`. Frame addresses were visually transcribed;
LLVM resolves symbols, while detailed source-line debug information is absent.
User has restored Android and retained USB connection.

The exact kernel has 1270 fixed-type metadata views, 1123 retained after the
unchanged VM/data-only filters. Host replay of the prepared kalloc policy and
XNU qsort produces 34 slots for size 48 at the compiled budget 260: 16 signature
zones + 17 type zones + 1 shared zone. This reproduces the photographed bound.
See [R17](kalloc-budget-r17.md) for the existing-tunable experiment.
