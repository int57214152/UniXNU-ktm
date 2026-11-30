# R20 original PMGR service publication

2026-11-11. R19 executed the original AMFI deferred configuration callback
and panicked while looking up `ApplePMGRNub`. R20 uses the original ApplePMGR
module already included in the same 11-module closure. The pinned Pagani
adapter loads that module, checks the original metaclasses, attaches a provider
and creates and registers a nub with the original factory. It exercises the
original AON read and write methods, which perform no MMIO in the pinned
21H461 implementation. AMFI, Image4 and the original TrustCache are preserved.
Qualcomm clock, voltage and power-state control remain open.

The adapter source is from `UniXNU-Pagani-Drivers` at
`f5017376415268fd39dcf0b3fd68a94661cee078`. Its WSL archive builder uses the
pinned SDK and prepares a late constructor. The native `bsd_init` calls the
adapter immediately after `bsd_bufferinit`. The adapter calls the constructor
inside the native metaclass registration lifecycle. The manual CPU0 entry
uses `-v serial=0 cpus=1 kt_fixed_zones=248 sheng-pmgr=2`.

The prelink audit verified all 24,029 pointer bindings, the eight absolute
PMGR symbols, the AON vtable slots 320 and 321, and the late initialization
branch. All original extents match R19 after normalizing native pointer
rebindings. The compiled allocation policy replay uses 31 slots at budget
248. The production loader parsers, allocation bound and FAT/boot readback
pass. Broad runtime and ABI qualification remain open.

The 70,279,168-byte image is `out/boot/ktm-original-pmgr-r20/boot.img` in the
parent workspace. SHA256
`a269d5e4f04beb40215f452536810159d6ce9746da1ede41b2c2ae44fc41c4ee`.
The exact R19 UEFI FD, v3 boot header and profile-pinned TrustCache are reused.
The ADT carries a fresh random seed. The menu defaults to exit without a
countdown.

Reproduction commands run in WSL from the parent workspace.

```sh
python3 scripts/build_ktm_pmgr_archive_probe.py
python3 scripts/build_ktm_prelink_host.py --pmgr
python3 scripts/build_ktm_selected_security.py --pmgr
python3 scripts/audit_ktm_pmgr_prelink.py
python3 scripts/analyze_ktm_kalloc_policy.py --pmgr
python3 scripts/build_ktm_original_security_probe.py --pmgr
python3 scripts/audit_ktm_r19_loader.py --pmgr
```

The phone passed the five B-slot firmware checks and accepted one temporary
boot. The user observed the UniXNU menu. The pre-entry USB snapshot is
20,673 bytes, CRC32 `80c939de`. The live FAT CRC `54014FEE` matches the host
payload and external configuration loaded. The parent workspace holds the
snapshot in `evidence/ktm/r20-preentry/` and the temporary-boot receipt in the
image directory.

After the manual CPU0 PMGR entry, the user saw green, blue and magenta bands
over the retained menu for about 30 seconds. The full-resolution photographs
identify `Failed to mount root device @IOKitBSDInit.cpp:984`. The exact R20
kernel symbols resolve the frames to `IOFindBSDRoot`, `bsd_init`,
`kernel_bootstrap_thread` and `Call_continuation`. This root-device lookup
occurs after the PMGR hook and before `vfs_mountroot`. R20 includes no root
RAM disk or native storage provider. The original R19 AMFI panic was not
reproduced during this boot. Direct PMGR publication telemetry remains absent.
Both sets of photographs and their checksums are in `evidence/ktm/r20-panic/`.

The next test uses the same kernel with a RAM-backed `md0` root. The existing
MockFS fixture expects a self-contained Darwin executable. The WSL LLVM 18
linker accepted the source object but left an `LC_LOAD_DYLINKER` command even
with `-static`. That intermediate requires `/usr/lib/dyld`, so it has not been
packaged as a standalone root image.
