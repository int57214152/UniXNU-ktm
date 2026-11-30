# CPU0 native XNU preparation — 2026-11-06

Host compilation is complete; this kernel has not been started on KTM.

## Fixed inputs and checks

- UniXNU base c1ecc5b74c9dc4ced13bcfbd81a2c3998025a5e5 and SM8750 source
  669bceeaadc298e085f33d393c941eaca9e2c08c.
- XNU 10063.141.1 / d8b80295118ef25ac3a784134bcf95cd8e88109f.
- DriverKit headers 2c2f96dc2b9a4408a43d3150ae9c105355ca3daa;
  TrustCache headers aca3beaa3dfbd42498b42c5e5ce20a938e6554e5.
- All seven kernel source references are pinned. Linux compiler-rt and Libc
  inputs are pinned; header restoration uses local Git-blob-verified files.
  A first compiler-rt TLS failure succeeded on the permitted single retry.
- All 61 selected patches applied in order to a private pinned XNU clone.
- Hardware DT audit matches CPU0 MPIDR 0, GIC 16000000/10000 and
  16080000/200000, redistributor stride 40000, 19.2 MHz timer, PSCI SMC.
- The ADT was independently decoded: CPU0 only, reconstructed GIC physical
  ranges, CHRP NVRAM checksum, required platform nodes and disabled peripherals.
  A stable private logical platform identity seed was generated; it is not a
  claim to have read a silicon ECID.

## Entry configuration

`configs/ktm_entry_defconfig` uses source corecrypto bootstrap, ArmDTPlatform
and ArmCpu. SoftwareAES and its original-method binding are deferred: the
qualified IOAESAccelerator/original-crypto prelink closure is absent from this
native-only candidate. The inherited AES option caused the first build to
refuse; it was disabled and its archive recipes removed, preserving the source
crypto provider. UFS, GPU and board PMGR operations are disabled.

The host-only wrapper retains `board.example = true`, uses two compiler jobs
and disallows network during compilation. No IPSW, original kernelcache kexts,
root volume or Data image is incorporated.

## Output

Native ARM64 MH_EXECUTE: 18482144 bytes.
SHA-256: `75052e413dc1e4206eac4b3ec77eeff202dd271f01db8f63819828189abaab3b`.
Virtual base fffffff007004000; entry fffffff007428488; span 1278000;
10 non-overlapping segments, executable entry, no undefined symbols.
ArmCpu, ArmDTPlatform, arm_init and source-corecrypto bootstrap symbols exist.

Parent-workspace artifacts:

- `out/kernel/ktm-entry-native-75052e413dc1.macho`.
- `logs/ktm-kernel-host-result.json`, `ktm-entry-kernel-audit.json`.
- `logs/ktm-entry-hardware-audit.json`, `ktm-entry-adt-audit.json`.
- `logs/ktm-entry-patch-audit.json`, `ktm-kernel-source-pins.json`,
  `ktm-kernel-sdk-pins.json`.

Commands are in `scripts/prepare_ktm_kernel_sources.py`,
`prepare_ktm_kernel_sdk.py`, `build_ktm_kernel_host.py` and the three audit helpers.

## FDT relay gap and R11

Source review corrected an earlier interpretation: R10's missing entry-argument
HOB was not solely an empty-payload message. This pinned Mu version never
produced the documented HOB consumed by UniXNURamDiskDxe.

R11 saves incoming x0 in callee-saved x19 before SEC platform calls, passes it
to SecEntry/SecMain and emits UINT64 HOB DAEE82E6-8090-4E72-BFB9-78C13CD4E359
after memory/HOB initialization. The selected platform assembly helper is RET;
the other pre-C helpers preserve x19. No FDT pointer is dereferenced by the new
SEC code. The consumer's existing logs are mirrored at DEBUG_LOAD.

R11 is an empty-payload menu diagnostic, not a kernel boot. Its purpose is to
verify the live bootloader FDT argument before introducing a real FAT initrd.
Consumer range validation and initrd reservation/lifetime still need review
against the actual handoff. Final EFI owned allocation and XNU ADT handoff
remain unverified. R10 is retained as the menu fallback.
