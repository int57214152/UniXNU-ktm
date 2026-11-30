# R18 Image4 boundary and prelink preparation

2026-11-07. No new device boot was performed for this preparation.

## Device evidence

IMG_1999.jpeg shows `image4 interface not available @kern_trustcache.c:472`.
Photo SHA256: 53b658591fc7ba517a1d1b80cf8d5d1dbe5a6df2ec045a51d38bfbb6503317ec.
Exact R18 diagnostic-kernel symbols resolve the frames as:

- fffffff007768350: trust_cache_runtime_init.
- fffffff0072d8794: kernel_bootstrap_thread.
- fffffff00742a4a4: Call_continuation.

The trust-cache call follows the audited mandatory full source-provider call,
its failure/non-null guards, PE_init_iokit and EARLY_BOOT dispatch. Reaching it
therefore establishes that R18 passed the old SHA1 fault and the full provider
initialization returned successfully. Individual POST test output was not
captured; this is control-flow evidence, not a certification claim.

The current native-only image has no original Image4/AMFI provider closure.
kern_trustcache first requires img4if, then AMFI version >=2. Those checks remain
unchanged. The iPadOS fragment enables TrustCache runtime and source MockFS;
although no external root/Data image was supplied, the inherited source fixture
mode was present. This is a dependency-incomplete OS configuration, not proof of
a usable root/userland. Next work supplies the real prelink services rather
than weakening the missing-provider checks.

Evidence: parent workspace evidence/ktm/r18-panic/{source.jpeg,panic.json} and
scripts/analyze_ktm_r18_panic.py. The exact photo is sufficient for this boundary;
no repeat merely to capture the same panic is needed. Modal-key test feedback
remains separate: the user confirmed on 2026-11-08 that it was not tested,
and that Android was restored with USB connected. No further phone action was
taken for the host qualification below.

## Matching inputs acquired

The fixed iPadOS 17.7.11/21H461 profile selects iPad7,1/j120ap. Bounded HTTP
Range requests fetched only KernelCache and two trust-cache members from the
official pinned-profile IPSW. Total transferred bodies: 34567377 bytes; the
6835124840-byte archive was not downloaded whole. Each HTTP request permits one
retry, refuses nonexact Range responses and has a total-transfer cap.

- KernelCache member: kernelcache.release.ipad7, 16238580 bytes.
- Decoded arm64 cache: 46415872 bytes; SHA256
  f18b4df865405f2a287b84977d7aca745e056d656d9fc9df1662970ce2969de7,
  exactly matching the selected kernelcache pin.
- StaticTrustCache member: 044-76040-038.dmg.trustcache, 59519 bytes.
- SystemTrustCache member: 044-76034-038.dmg.trustcache, 1871 bytes.

Manifest, paths and hashes: logs/ktm-prelink-inputs.json in the parent workspace.
No root-volume disk image or device partition was downloaded or written.

## Host-only prelink experiment

scripts/build_ktm_prelink_host.py temporarily selects prelinked crypto in the
existing SDK tree and restores the original entry .config in finally; restoration
was verified. TrustCache runtime stays enabled. The raw kernel has no undefined
imports. Native source and prelinked provider selection now suppress both the
source-only caller and definition in prelinked mode; changing modes invalidates
both affected objects. This does not change source-mode R18 semantics.

The prototype includes 30 code components plus a codeless dependency, including
AppleImage4, AppleMobileFileIntegrity and corecrypto. 69294 emitted pointers
match the plan: 42532 kernel bindings and 26762 intercomponent bindings. The
emitter inventory preserves 260779 internal PC-relative encodings and records
the pinned AMFI early security initializer.

Prototype size: 50995200 bytes; SHA256
593428e567c233c32658b8d6bcd2303d3bb25813b53ea06e53794b14672ff689.
Its raw native input is archived as ktm-prelink-native-b0f73247cc76.macho.

A second security-root-only prototype reduces the requested roots to Image4,
AMFI and corecrypto. Their dependency closure still contains 11 code components,
including AppleARMPlatform/ApplePMGR interfaces, with 24029 pointer bindings.
This gives a smaller scope for ABI and hardware-matching review.

## Qualification still required

Both reports explicitly retain `abi_qualified=false`,
`instruction_relocation_complete=false`, `register_dataflow_qualified=false`,
`runtime_qualified=false`, and **loadable=false**. Successful construction and
pointer-byte checks do not establish those properties. No boot image or device
whitelist entry was created for either prototype.

Next: qualify native/original kernel ABI bindings and C++ layouts, preserved
register/data references, early security-provider ordering, and matching rules
for hardware-specific dependencies on SM8750. Keep the original checks and the
guarded pipeline until a concrete test candidate is justified. Original
trust-cache bundling and final ADT/loader allocation checks follow qualification.

Parent-workspace artifacts: logs/ktm-prelink-host-result.json,
ktm-prelink-candidate-audit.json, out/kernel/ktm-prelinked-593428e567c2.macho,
its .prelink.json report and out/host-checks/ktm-security-prelink/. This is a
host-analysis milestone, not a new loadable firmware release.

## Release-cache ABI configuration (2026-11-08)

The minimal closure binds 16276 sites to 950 unique kernel targets: 863
functions, 56 data targets, 15 class-data targets and 16 vtables. There were
no executable/data protection-category mismatches. This inventory is not a
C calling-convention or structure-layout proof.

Of 209 shared exported vtables, OSKext initially differed: original 80 method
slots, native 82. The two native-only slots are `registerWithDTrace` and
`unregisterWithDTrace`, conditionally declared under CONFIG_DTRACE. The exact
original/native start() entry prologues match for ten instructions; the first
three virtual-call offsets differ by exactly 16 bytes. Thirteen unique short
branch-free method bodies correlate at a two-slot offset later in the table.
This identifies a real DEVELOPMENT/RELEASE configuration difference, rather
than just inferring a cause from the source-version strings.

The OS-owned `release-cache-dtrace-abi.patch` removes config_dtrace from the
BCM2837 DEVELOPMENT/DEBUG configuration used with this release-cache profile.
The PAN POST still runs: the patch exposes its existing saved-PSTATE helper
under CONFIG_XNUPOST. DEVELOPMENT task-reference tracking also still runs:
the existing thread_get_kernel_stack implementation is moved outside its
DTrace conditional without changing its body. The first two rebuilds exposed
those respective declaration/link prerequisites; the third rebuild passed.
All six subsystem configuration headers disable DTrace. The resulting native
kernel has zero undefined symbols and the real stack accessor. OSKext is now
80 slots with start() at slot 36; all 209 compared vtables have equal lengths
and no known-name slot mismatch. 197 tables still contain unnamed original
slots, so this is not a complete ABI proof. No existing R18 artifact was modified.

Native SHA256: 45bb7f3dd62cd9b2d8fe6ce54459937d7530823aec843356783a2f2a2b9d622d.
Full 30-component host prelink SHA256:
c0be722c486691c32742c77ad94db173b29877f10ee05557d41eddd65febc9d5.
Unfiltered 11-component prelink SHA256:
6306129d82cb0ef2ce045682bcbbb08621bc04f623e6dbf2c4e87c79ee55be6e.
The entry configuration was restored. Rebuild evidence:
logs/ktm-dtrace-abi-rebuild.json and ktm-security-abi-dtrace0.json.

Evidence: scripts/prepare_ktm_dtrace_abi.py,
prepare_ktm_pan_post_declaration.py, prepare_ktm_stack_accessor_scope.py,
logs/ktm-dtrace-abi-source.json and ktm-oskext-slot-correlations.json.
The embedded original version is 10063.142.1.703.8; the profile source remains
pinned to 10063.141.1. The DTrace finding does not eliminate other ABI questions.

## Original hardware personality review

The exact R18 ADT was decoded without changing its private identity inputs.
Its name/compatible/device_type/model values were compared using the criteria
of IODTCompareNubName. AppleImage4 matches /defaults. Neither AppleARMPE's
AppleARM name nor AppleBringUpPMGR's pmgr1,bring-up name occurs in that ADT.
These are name-criterion findings, not proofs about indirect calls or start().

AppleARMCPU **does** match /cpus/cpu0 through device_type=cpu. Native ArmCpu
has score 2000 versus 100 for AppleARMCPU, but priority alone does not prove
the foreign probe/start path cannot execute. The board now supplies an exact
cache/dictionary personality policy to omit only this incompatible automatic
matching entry. AppleARMBootPerf,
AppleARMSFRManifest, CoreAnalyticsHub and IOReportHub also have IOResources
personalities requiring separate startup review.

Evidence: scripts/audit_ktm_security_matching.py and
logs/ktm-security-matching-inventory.json. Hardware matching and overall
loadability remain unqualified.

## Native CPU selection result

XnuPrelink's legacy emitter now accepts an explicit personality-policy JSON.
The interface and English/Chinese documentation are in the component. It
checks the original cache hash, selected bundle, exact full dictionary and
duplicate requests; security extensions and the last codeless personality
cannot be omitted. The policy is included in the generated KCID.

Board integration: `[kernel.prelink] extra_args` names
`kits/ktm/prelink-personalities.json`, resolving to the device package's
`package/prelink-personalities.json`. It omits AppleARMPlatform/AppleARMCPU.
The actual emitted metadata differs from the unfiltered minimal prototype
only by that entry and the generated KCID. All other module metadata, all
nonmetadata segments, all original component code hashes, and all 24029
bindings are identical. Image4/AMFI initialization metadata is preserved.

65 component regressions passed, including full synthetic emission, original
code/other-personality preservation, stale-pin/dictionary rejection and
security/codeless constraints. The real-input output is
out/host-checks/ktm-security-native-cpu/kernel.macho in the parent workspace,
49893376 bytes, SHA256
b3902e10ae40dfce87f0ded6dea305a6eddc36a81221cce9ad88788a347aeb36.
Evidence: scripts/build_ktm_selected_security.py and
logs/ktm-security-native-cpu.json. This removes the known automatic CPU
matching collision; resource-service startup and indirect hardware calls
remain separate review items. No new boot image was assembled or tested.

## Address-reference review

20172 adjacent ADRP+ADD/unsigned-load/store pairs in the minimal closure
resolve inside the exact selected component extents. The page-aligned constant
slide preserves those computations. 39 non-adjacent/other consumers remain;
their pinned disassembly windows are saved for control-flow review. These
checks do not certify indirect calls or arbitrary register arithmetic.
Evidence: logs/ktm-security-adrp-pairs.json and ktm-security-adrp-remaining.txt.
