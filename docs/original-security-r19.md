# R19 original-provider entry diagnostic

2026-11-08. Host assembly and scoped pretest checks passed. R19 was temporarily
booted once following video readiness and fresh device checks. This is a controlled CPU0 diagnostic experiment, with
broader ABI and runtime qualifications still open.

The user confirms the menu. The pre-entry USB snapshot is independently
verified: 20673 bytes, CRC32 19787183, SHA256
687a74dea99c9a2cd124637c15e6cc99c64b6f9e2b9f66064ad6c53404cf5fe4.
FAT CRC DF8FD6E8 agrees with the exact host payload; owned publication and
external three-entry configuration succeeded. Evidence is archived in the
parent workspace evidence/ktm/r19-preentry/.

The manual XNU entry reached `AMFI: No PMGR? @ConfigurationSettings.cpp:235`.
The four original AMFI frames and native `thread_call_invoke`,
`thread_call_thread` and `Call_continuation` resolve against the tested image.
The original configuration callback waits up to 30 seconds for an
`ApplePMGRNub` service. The photograph and symbolization are archived in
`evidence/ktm/r19-panic/`. The user confirmed Android recovery. The next
experiment is documented in [R20 PMGR](original-pmgr-r20.md).

## Inputs and changes

R18 reached `image4 interface not available` in trust-cache initialization.
R19 supplies the real original AppleImage4, AppleMobileFileIntegrity and
corecrypto roots plus their 11-module dependency closure from the pinned
21H461 cache. Cache SHA256:
f18b4df865405f2a287b84977d7aca745e056d656d9fc9df1662970ce2969de7.
All original component executable bytes and initialization metadata remain.
The board policy omits only the incompatible AppleARMCPU automatic personality;
native ArmCpu serves CPU0.

The native DEVELOPMENT kernel matches the original 80-slot OSKext DTrace
configuration. The real PAN POST helper and task-reference stack implementation
are retained. Native and selected-original kalloc metadata were replayed:
1478 records, 1312 retained; `kt_fixed_zones=248` requires at most 31 slots.

The exact original two-module TrustCache bundle is 61356 bytes, with 2478 and
76 entries. SHA256 7416ca4f8377146626bb284e2133c76bee6cb4e3ee0af5d648b186235a7323a7
matches the profile's accepted digest. Modules are unchanged. The ADT differs
from R18 only in a fresh random seed and a zeroed TrustCache handoff placeholder.
No external root/Data image is supplied; inherited source MockFS fixture mode
remains compiled.

R18's exact tested UEFI FD and v3 packaging are reused. The menu defaults to
exit without a countdown. The manual entry is
`KTM R19 CPU0 original security entry`, arguments
`-v serial=0 cpus=1 kt_fixed_zones=248`.

## Scoped reference and service review

20172 adjacent address pairs have selected-module targets. The remaining 39
ADRP definitions were followed through local branches until direct base-memory
uses, concrete address formation or clobber. That bounded scope reports no
outside target: 57 memory uses and five formed addresses. Five pointer-valued
stack stores are recorded explicitly. Subsequent buffer arithmetic and indirect
call semantics are not thereby certified.

Stripped resource-class identities were recovered from exact class-name
references, metaclass objects, getter functions and instance vtables. IOService
probe/start/stop slots 85/86/87 locate the corresponding original implementations.
The exact supplied ADT lacks BootPerf's /chosen/carveout-memory-map and SFR's
secure-boot-hashes/boot-manifest-hash. Their checked lookup paths fail before
manifest/profile memory mapping. IOReportHub's inspected start delegates to
IOService and registers the service. CoreAnalyticsHub sets up locks, software
queues, workloops and timers; its callbacks require runtime observation.
AppleImage4's original start is preserved, and /defaults is supplied.

## Host results and limits

The production Mach-O parser accepts the exact diagnostic kernel. The production
ADT and TrustCache validators were compiled and run on the actual files.
TrustCache has exactly one zeroed placeholder; RAM disk, GPU addon and root-policy
sidecars are absent. The kernel VM span is 66138112 bytes, with 66224128 bytes
required before free RAM in the 268435456-byte allocation window. A real EFI
allocation remains a runtime check. All four FAT files were read back and hashed,
and the shared packer checked the v3 boot container.

2316 diagnostic bytes differ from the host prelink input, all inside native
__TEXT_EXEC. Every original component text range remains unchanged, including
corecrypto's POST code; no source-provider HMAC resealing applies to this mode.

The emitter's `abi_qualified`, `runtime_qualified` and `loadable` flags remain
false. 197 shared vtables contain unnamed original slots, and complete C/C++
layout/call compatibility is not proved. Scoped host checks justify one manual
diagnostic entry to collect registration/panic evidence; they do not promote
production loadability or establish a usable operating system. No missing
provider or policy failure check was removed.

## Artifacts and procedure

- Boot image: parent workspace out/boot/ktm-original-security-r19/boot.img,
  70279168 bytes, SHA256
  b119537bd8a3f3e57f61eeb3eb58fa75c157e80afcedb051bcb3f0179c82a2da.
- Diagnostic kernel SHA256:
  a0590361205f97eea2708576b8c2718b573dafff201850a850d85292f71c8a33.
- UEFI FD SHA256:
  a53e13a0ccc963066c49ebe98ce921bfed3e536a21e894888e122bc2aed9a657.
- Parent evidence: logs/ktm-r19-final-audit.json, ktm-r19-loader-audit.json,
  ktm-security-kalloc-policy.json, ktm-security-adrp-traces.json,
  ktm-resource-service-entries.json and ktm-resource-service-starts-annotated.txt.
- Reproduction: scripts/build_ktm_original_security_probe.py,
  audit_ktm_r19_loader.py and finalize_ktm_r19_audit.py.

After Android/USB/video readiness, perform fresh device identity and B-slot
firmware preflight, then exact-hash fastboot temporary boot once. Start the
USB receiver after fastboot succeeds. Export a UEFI snapshot first and wait for
receipt; then select the manual R19 XNU entry once while recording the screen.
Capture the first panic or subsequent progress, preserve the result and restore
Android. Record phone-key return behavior separately. Do not automatically
repeat the test or write a device partition.
