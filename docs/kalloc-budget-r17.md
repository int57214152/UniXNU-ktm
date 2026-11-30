# R17 fixed kalloc budget candidate

2026-11-07. Device passed the prior fixed-kalloc assertion and reached IOKit
platform initialization, then faulted on a null crypto function table.

R16 successfully entered XNU and reached vm_mem_bootstrap/kalloc_init, then
asserted at kalloc.c:1779 because a fixed-size category exceeded its 32-entry
zone array. The source assertion remains necessary to prevent an overflow.

## Reproduction using the exact kernel

`scripts/analyze_ktm_kalloc_policy.py` checks the R16 kernel SHA, decodes its
64-byte fixed kalloc view records and plain mapped pointers, validates flags,
applies the same VM/data-only filters and signature/name grouping, then compiles
the actual prepared policy functions and XNU qsort for a host replay. No kernel
source changes are made. Host header plumbing is replaced and DEBUG/DEVELOPMENT
are zero, omitting the startup-phase/current-num_zones diagnostic check that
requires live kernel state. All policy arithmetic and qsort ordering remain.

The 1270 views yield 1123 policy views. The compiled kt_fixed_zones value is
260. The size-48 class has 33 unique signatures and 51 additional types; the
policy assigns 16 signature zones and 17 type zones, plus one shared slot:
**34 > 32**. These are host-reproduced counts consistent with the device panic,
not counts printed by the photo itself.

The unchanged policy's minimum signature guarantee is 48 zones. Scanning budgets
from 260 down to that guarantee gives the largest fitting budget **248**. It
assigns size 48: 15 signature zones + 16 type zones + one shared slot = 32.
Every nonempty size class retains a signature zone and fits the array. Adjacent
budget 249 requires 33 slots and fails the same bound; 260 requires 34.

Reports: `logs/ktm-r16-kalloc-policy.json`, `ktm-r16-kalloc-host-replay.txt` and
`out/host-checks/ktm-kalloc-policy/` in the parent workspace. The dataset is this
native-only kernel; a different prelink population requires a new analysis.

## Controlled R17 change

R17 uses XNU's existing TUNABLE(uint16_t, kt_fixed_zones, ...) startup argument:
`-v serial=0 cpus=1 kt_fixed_zones=248`. The native kernel, its assertions,
diagnostic probes and source-provider HMAC are byte-identical to R16. This
does not disable typed allocation or integrity selftests. The isolated payload
configuration carries the argument; the guarded ordinary board pipeline is not
retuned globally before device verification.

Boot image, 70279168 bytes, SHA256:
`04b307bc32d9defa4121147bfff3925ea863f1785b8d83b1cac564af75d338e3`.
Kernel SHA256: `a3cf92bfd94193764b6568922481da1bef52f769591f9454ea2b105ee7df0d5e`.
FD SHA256: `d1cfdccc034e3f8e56e432a1d7977ec4b06a95fc20e22a444576938e38e60c6b`.
FAT SHA256: `c7220da6a987c3c309aa2efc99222a96d098e2f57498ddf524c01488e951afc9`.

Command: `python3 scripts/build_ktm_xnu_entry_probe.py --kalloc-budget-test`.
The builder refuses a mismatched policy/kernel input and requires the selected
bound checks. Probe/seal tools run on a copy; the resulting kernel hash must
equal R16. Independent HMAC, change-boundary, FAT extraction/hash and v3 boot
unpack checks pass. The menu adds KTM R17 CPU0 XNU entry; default is exit and
there is no working-input countdown.

## Device checkpoint

After fresh Android preflight and recording readiness, temporarily boot once.
Export the UEFI snapshot through Tools, then manually select KTM R17 CPU0 XNU
entry while recording. Check the loader's displayed command line includes
kt_fixed_zones=248, then preserve the next panic/checkpoint or reset. Passing
the host replay is not proof that this startup argument fixes the runtime
failure. Root, storage, userland and peripheral qualification remain pending.

## First kernel entry result

User supplied IMG_1997.jpeg from the first R17 kernel attempt, before the
subsequent UEFI-only repeat. Photo SHA256:
`ce140a89ef9829bacfebf6023e5f08fdc1977b65f671b698b51bb88d2948c042`.
PC `fffffff0078df35c` resolves to sha1_init; LR `fffffff00794981c` resolves to
IOPlatformExpertDevice::generatePlatformUUID. ESR is 96000005, FAR is 28 and
x22 is zero. The exact PC instruction is `ldr x20, [x22, #0x28]`. The preceding
load takes x22 from g_crypto_funcs at fffffff0071c8738. This is a null crypto
function-table read, not an unresolved numeric address.

The stack resolves through synchronous exception handling, platform UUID
generation, PE_init_iokit and kernel_bootstrap_thread. Reaching this later path
shows that the prior kalloc assertion was passed. The command-line value was
not directly photographed, so its actual numeric runtime value is inferred
from the exact tested image/configuration and progress, not a new printed count.

Prepared startup.c invokes PE_init_iokit at line 700, then dispatches
STARTUP_SUB_EARLY_BOOT at 709. The linked source_corecrypto14_bootstrap registers
at EARLY_BOOT/FIRST. IOPlatformExpertDevice generates its UUID using SHA1 before
that provider callback executes. Source, instruction and registers agree on the
ordering defect. The next kernel change needs to qualify provider prerequisites
and arrange full provider initialization before its IOKit consumer; do not mask
the null access or remove identity properties. Existing photo/registers suffice
for this fault; no extra device capture is required now.

Analysis: `scripts/analyze_ktm_r17_panic.py` and
`evidence/ktm/r17-panic/panic.json` in the parent workspace.

## Repeated boot and USB/UI result

The user explicitly requested another temporary boot to obtain the UEFI log.
The repeat completed in 2.007 seconds with all preflight checks. Snapshot
`ktm-uefi-usb-20261107-171241-0000000091b4b95e.log` was successfully received:
20673 bytes, CRC32 705c0aba, SHA256
`c03f753f8f5684aaf4e52c8b17c81c1a38895a1a8d74848bd42505712cba3788`.
Saved-file checks and receiver acknowledgement passed. Its live FAT CRC
A7F66875 matches the R17 host FAT; external config loading succeeded. No second
kernel entry is claimed. The user subsequently selected the old interface probe
and reported being unable to return.

The normal menu accepts SCAN_RIGHT/SCAN_SUSPEND for phone Power, while both USB
tools originally accepted only Enter/Escape for leaving their modal pages.
Board source now accepts any nonzero key (including Volume/Power) and labels
those controls. This source-only UI correction has not been built or tested;
the running R17 FD is unchanged. Probe also has an intended 30-second timeout,
but the reported stuck session's timer behavior was not observed. Current data
is saved and the phone may be restored using the known manual restart method.
