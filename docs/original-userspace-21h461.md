# Original 21H461 userspace

R23 demonstrated a local PID 1 fixture and a 4096-byte page size on Ace 6.
The next test input is the original `iPad7,1` iPadOS 17.7.11 build
`21H461`, erase identity `j120ap`.

| IPSW manifest component | ZIP member | Compressed bytes | Image bytes |
| --- | --- | ---: | ---: |
| OS | `044-76040-038.dmg` | 5,157,406,069 | 5,157,406,069 |
| Cryptex1,SystemOS | `044-76034-038.dmg` | 1,321,525,120 | 3,303,014,400 |

The OS member was exposed through a read-only range-backed FUSE file in WSL.
The APFS volume reports UUID `04769D26-2CA0-4825-B443-E2E5F88300F2`
and name `DawnUpdate21H461.J120J121J207J208OS`. Its original files were
copied from `root/sbin/launchd` and `root/usr/lib/dyld`. The UniXNU
userspace audit verified all 354 original signature pages and found each
CodeDirectory exactly once in the original static TrustCache.

| File | cdhash | 4 KiB signature pages |
| --- | --- | ---: |
| `sbin/launchd` | `1d52c69747dffc4b1937d241bdbc9cee3b22df18` | 131 |
| `usr/lib/dyld` | `b479f90e05545314cb843410c3d98ef84d926710` | 223 |

The copied files and trust module are cached under
`.cache/firmware/target-volumes/` in the WSL UniXNU checkout.
The parent workspace holds the audit at
`logs/ktm-original-userspace-audit.json`. Extraction used apfs-fuse
`66b86bd525e8cb90f9012543be89b1f092b75cf3` and its pinned LZFSE submodule.

The full member transfer uses `scripts/prepare_ktm_userspace_volumes.py`.
It keeps contiguous range data for resumption and checks the ZIP CRC and
profile SHA-256 before publishing each image. The SystemOS audit then
uses the selected image read-only and checks the shared-cache signatures
against the original System TrustCache.

On 2026-11-11 the OS transfer stopped after one retry when the Apple CDN
connection closed and DNS lookup then failed. The resumed transfer reused
3,623,878,656 bytes and completed both volume members. The ZIP CRCs and
profile SHA-256 pins passed. The receipt is
`logs/ktm-userspace-volumes.json`. The OS audit was repeated from the
verified local image with matching results.

The SystemOS volume UUID is `8846FE78-2910-4297-AF97-D59BB6F8FC16`.
All 53 ARM64 shared-cache files have 4 KiB-aligned mappings. Every original
signature block verified, and each cache CodeDirectory was found in the
original System TrustCache. The host report is
`logs/ktm-original-dyld-cache-audit.json`.

`launchd` imports libSystem, libobjc and Swift libraries. The dyld shared
cache and its mapped signing blocks are part of the next validation.
The R23 kernel includes the native 4 KiB signature hash cache. Original
userspace has yet to exercise it on ktm. The device's fastboot download
limit is 805,306,368 bytes, so a temporary boot image cannot carry the
complete original volumes. A device test with full volumes needs an
independent storage path and APFS integration.

The APFS prelink candidate adds the original APFS, AppleARMWatchdogTimer and
AppleEffaceableStorage components to the R23 native kernel input. The
structural comparison preserved 24,029 prior bindings and 44 extents, and
the fixed allocator replay reported a maximum of 28 slots at budget 248.
The host records are `logs/ktm-apfs-prelink-host.json`,
`logs/ktm-apfs-abi.json` and `logs/ktm-apfs-kalloc-policy.json`. Runtime
ABI, storage-driver attachment and mounting remain unverified.

The host storage image is `out/storage/ktm-21h461/unixnu-root.img`.
`scripts/build_ktm_userspace_storage.py` checks the two pinned DMGs,
decodes the original disks, and builds their read-only `SHNGROOT` windows.
It verifies the manifest and each window by reading the finished image.
The image is 9,382,658,048 bytes. Its SHA-256 is
`fd43ee7035ce185ce4215ac93fdc006fd784a54b3b7442e21457c226cbe03093`.
Host APFS readback mounted both windows from this image and read the
original `launchd`, `dyld` and the main ARM64 shared cache. Window offsets,
file digests and source pins are in `unixnu-root.json` and
`apfs-readback.json` next to the image.

`scripts/build_ktm_selected_security.py --storage-abi` prepares the APFS
and original IOStorageFamily candidate. `scripts/audit_ktm_storage_abi.py`
compiles `package/KtmUfsBlock.cpp` against the pinned public storage
headers, matches its 190 virtual slots to the original class and records
its 11 original storage imports in `logs/ktm-storage-abi.json`.
The adapter reports 512-byte read-only blocks over the existing UFS
window reader and requires a verification callback before copying data
to an IOKit client. The root build will use that callback to authenticate
OS and SystemOS reads from an allocated storage area.

R32 verified the late storage metaclass initialization and the first
IOKit publication on Ace 6. Original IOStorageFamily attached and
published a read-only 8 KiB `IOMedia` window over the two known GPT
blocks. The first physical block was checked byte for byte on the
IOKit path. USB recorded `INIT=00000000 WHOLE=1 FSR=00000400 READ=1`,
and Android booted again after the USB reset. Reproduce with
`python scripts/test_ktm_usb_reboot.py --revision 32`.

`scripts/build_ktm_root_block_hashes.py` builds the SHA-256 table for the
original OS and SystemOS windows. It checks the manifest pin and the full
digest of each window as it builds the table. The output and readback
record are under `out/storage/ktm-21h461/`. The root publication build
must bind this table to the boot payload and check each block before
giving it to a filesystem client.

The primary and backup device GPT agree. LUN 0 has no unallocated gap
inside the usable range. The offline 16 GiB split preview uses GPT entry
16, starts at LBA 244907776, and leaves Android userdata at its existing
start. Both F2FS superblocks agree in Android, with 4096-byte blocks and
one segment per section. The preview depends on recovery support for
the resize operation. See `evidence/ktm/r32-storage-topology/geometry.json`.

R33 selects the original OS UUID in the ADT, restores the two unmodified
Apple TrustCache modules, and publishes SystemOS before OS through the
verified UFS windows. With the current GPT it reached the missing
`unixnu` partition branch. The subsequent USB diagnostic stopped at the
DMA buffer check before enumeration. The screenshot does not identify
which allocation condition failed.

R34 moves the block hash table after the original storage image and
embeds only the 17,893 hash-page digests in the boot kernel. The combined
`unixnu-root-paged.img` is 9,455,947,776 bytes. The driver checks each hash
page before using it to verify individual volume blocks. The 70,279,168
byte boot image retains the 256 MiB loader allocation used by R32.
R35 additionally requests page-aligned USB DMA memory below 4 GiB and
reports allocation, bus address and contiguous length if the check fails.

R35 successfully reported the missing partition over USB and returned
to Android. R36 also passed this device check. R36 prepares the
SystemOS volume as a read-only APFS union mount before launchd exec.
It binds the mounted root and SystemOS device to the unique expected
UUIDs and checks ancestry to their live hash-verifying block services.
The normal XNU root authentication and dyld startup policy remain in
effect. Host readback verifies the files that should appear through the
union view. A device test with the original volumes provisioned is
required to verify the mount and the first original PID 1 execution.

R37 adds an opt-in USB checkpoint for an ARM64 user-mode system call
by PID 1 after SystemOS mount verification. The diagnostic image enables
`ktm-pid1-checkpoint=1`. Once the original volumes are provisioned, use
`python scripts/test_ktm_usb_reboot.py --revision 37 --require-userspace`
to require this evidence and record the user PC and syscall number. The
earliest observed instruction stream can be dyld in the launchd process.
This checkpoint does not measure launchd service availability.

The original IPSW provides three IM4P root-hash payloads. Their SHA-384
digests match both `j120ap` build identities in `21H461`, and each is
marked for personalization. The bounded audit is
`scripts/audit_ktm_apple_root_inputs.py`, with results under `logs/`.
The digests identify the original inputs. Native root authentication on
ktm still requires device evidence.

R37 reached the post-mount `FSIOC_KERNEL_ROOTAUTH` check on Ace 6 and
stopped at `rootvp not authenticated after mounting`. The framebuffer
photo and the confirmed return to Android are in
`evidence/ktm/r37-xnu-usb/20261118-032739-557409Z/`. The USB receiver
timed out before the PID 1 checkpoint.

`scripts/build_ktm_verified_root_policies.py` generates UniXNU VerifiedRoot
policies for the same OS and SystemOS windows. It recomputes each window's
SHA-256 and compares every block hash with the table provisioned on Ace 6.
The signed envelopes and public anchor are under
`out/storage/ktm-21h461/verified-root-policies/`. The private signing key
is stored with mode 0600 in WSL.

R38 embeds the signed headers and public key in the kernel. Before
publishing either APFS window, the UFS driver verifies the signatures and
streams the hash table through the existing verified 4 KiB page reader.
It checks each window's signed table digest and binds the policy to the
expected UUID and image digest. The existing read callback verifies the
requested data block against that table. The root authorization callback
requires a unique read-only IOMedia with the verified OS provider in
its ancestry. XNU still calls the native root authentication ioctl.

The host prelink audit checks both authentication calls and the policy
bytes in the linked image. The temporary test uses
`python scripts/test_ktm_usb_reboot.py --revision 38 --require-userspace`.

R38 reached the original `/sbin/launchd` exec after the read-only
SystemOS union mount. Exec returned `ENOTSUP` (45). Offline inspection
found type 4 `com.apple.decmpfs` attributes and resource forks on both
`launchd` and `dyld`. The R38 prelink omitted the matching zlib
decompressor, and XNU returns `ENOTSUP` when reading a compressed file
whose codec is unavailable. The photo and APFS attribute report are in
`evidence/ktm/r38-xnu-usb/20261118-034527-145834Z/` and
`logs/ktm-launchd-apfs-attributes.json`.

R39 adds the original `AppleFSCompressionTypeZlib` component from the
same kernelcache. The board patch starts it before PID 1 exec. The
UFS read policy verifies compressed file blocks before APFS
decompresses them. The prelink audit checks the added component and its
load call and compares the previously selected original components.

R39 entered EL0 on Ace 6 with the original 21H461 volumes provisioned.
The USB receipt records `COMM=launchd PC=0000000100522fb4 SYSCALL=74`
after the verified SystemOS mount. This is the first observed user-mode
system call of the original PID 1 process. Service startup and Data
persistence remain unverified. The temporary boot image is
`out/boot/ktm-ufs-inspect-r39/boot.img` with SHA-256
`5466eead0d6c65ee9db6ceaf8622d4c304802f406bc82718d7f0778f458c4737`.
The automatic Android follow-up timed out after 180 seconds. A later
ADB check confirmed the same device completed a new Android boot.
Both results are in `evidence/ktm/r39-xnu-usb/20261118-035456-202758Z/`.

The R39 host receiver requested a USB reset after saving the checkpoint.
The device acknowledged the request, and the user saw the boot log flash
before a reboot. R40 omits the PID 1 checkpoint boot argument so launchd
can continue. R40 uses the same signed APFS windows and zlib component
and runs as a temporary fastboot image without a host USB reboot receiver.

The R40 device photo shows the firmware menu retained behind green, blue,
and magenta handoff markers. The R40 kernel diagnostic build identifies the
magenta marker as entry probe stage 2, before MMU enablement. No panic text
or userspace presentation is visible. The photograph cannot locate a later
stop or establish whether PID 1 ran on this boot. See the workspace record
`evidence/ktm/r40-screen/screen-observation.json`.

R41 adds `ktm-screen-console=1` to select XNU text console mode on the
inherited framebuffer. The loader audit checks that the kernel contains
the argument and that the staged configuration requests it. The signed
root and SystemOS windows, original TrustCache, and zlib component were
checked again. The PID 1 USB checkpoint remains inactive in this test.
See `logs/ktm-r41-loader-audit.json` for the host validation.

The R41 console displayed the original OS and SystemOS APFS mount
completions, `/sbin/launchd` execution, and Darwin Ignition 1.0.0. The
PID 1 shared region query returned `ENOMEM` while looking for its first
mapping. The XNU syscall defines this result for an empty shared region,
and the Ignition banner appeared after it. The swap file open returned
`EROFS` before PID 1 started. The final visible Ignition argument was
`halt after stage: n/a`, and the user confirmed that the screen stayed
there. No panic or graphical userspace was visible. See
`evidence/ktm/r41-screen/screen-observation.json`.

R42 keeps the R41 console and records the entry and return of up to 64
selected BSD syscalls from the original PID 1. The trace prints the file
path when available and skips numbered dyld subcache path probes. The
image audit verifies the trace and console arguments, zlib preload, and
the original read-only root policy. See `logs/ktm-r42-loader-audit.json`.

R42 stopped in the added path trace. The packaged kernel disassembly
places the fault at the first write through the length pointer in
`copyinstr()`, with `x3` and FAR both zero. The caller passed NULL.
R43 passes a stack length variable and the loader audit verifies the
compiled call site. The regression check rejects the R42 packaged
kernel. See `evidence/ktm/r42-screen/screen-observation.json` and
`logs/ktm-r43-loader-audit.json`.

R43 printed successful PID 1 `open` calls for `/dev/null` three times
and `/dev/console` once. Darwin Ignition printed its arguments afterward.
The last visible line was `halt after stage: n/a`. R43 did not trace
Mach traps or BSD calls outside the selected set, leaving the subsequent
execution state unresolved. See `evidence/ktm/r43-screen/screen-observation.json`.

R44 adds an ARM64 SVC trace after the original PID 1 successfully opens
`/dev/console`. It records the trap number and saved user PC for up to
64 BSD or Mach calls, skipping clock reads and console writes. It also
records the saved return value when a call returns through the handler.
See `logs/ktm-r44-loader-audit.json`.

R44 showed four PID 1 `sysctl` entries, with successful returns for the
first three. The fourth began after the Ignition argument dump. Saved PC
`0x100c61940` matches the original dyld's `__sysctl` resume address after
applying slide `0x100c2d000`. The original dyld first uses
`sysctlbyname` for `kern.bootargs`, prints the arguments, then resolves and
reads `security.mac.img4.ignition_blob` in `configuration_init`. This
sequence points to the Image4 read as the last observed entry. The actual
device MIB and wait stack were unavailable. Host analysis of the R44
prelink confirmed that the original Image4 handler calls the source
kernel's gate wait. See `evidence/ktm/r44-screen/screen-observation.json`
and `logs/ktm-r44-image4-ignition-audit.json`.

R45 links the existing SoftwareAES provider for the original
IOCryptoAcceleratorFamily. The arm64 object uses the KTM compile recipe,
and all 22 recorded original binding addresses fall within the selected
family's prelinked extents. The image audit checks the NativeAES
personality and the known-answer test state symbol. The provider supports
software keys. Kernel service registration and the Ignition read still
require device evidence. See `logs/ktm-r44-software-aes-host.json` and
`logs/ktm-r45-loader-audit.json`.

R45 progressed beyond the last visible R44 Ignition call. PID 1 opened
the SystemOS dyld cache directory and ARM64 main cache and completed
`fstat64`. The preceding `__mac_syscall` returned `ENOPOLICY`. The
process exited with an `OS_REASON_LIBXPC` description reporting failure
from `sandbox_get_container_expected()` during container initialization.
The R45 prelink omits the original Sandbox module. See
`evidence/ktm/r45-screen/screen-observation.json`.

R46 includes the original Sandbox and its AppleMatch dependency and
requests Sandbox startup before the original `launchd` exec. The host
check compares both packaged executable extents with the pinned original
kernelcache and verifies the `mac_policy_register` binding. The trace
also records the policy name for PID 1 MAC calls. Device registration
and the container query are pending. See `logs/ktm-r46-sandbox-host.json`.

R46 progressed past the R45 container initialization exit to `mount`
running as PID 3. That child exited with status 66 and signal 0. Its
stderr and the earlier Sandbox registration line are outside the
available screen evidence. The packaged R46 ADT lacks `boot-manifest-hash`.
The same OS build on E5 reported that missing property before the same
mount exit. See `evidence/ktm/r46-screen/screen-observation.json` and
the [E5 comparison](https://github.com/Enceka/UniXNU-e5/blob/9acab102d6af368e5f41e9ceb04dd0197ad6ad7d/docs/logs/e5tw-r2-summary.json).

R47 packages the exact R46 kernel and publishes a development image-set
identity under `/chosen`. It computes SHA-384 over the NUL-terminated
`KTM.Bringup.ImageSet.v1` domain and the ordered pair of one-byte image
roles and their verified SHA-256 digests. The audit checks the original
VerifiedRoot page index, signature and content verification records, and
the two added ADT properties. It also checks the firmware, kernel, boot
arguments and TrustCache against R46. See `logs/ktm-r47-loader-audit.json`.

R47 advanced past the R46 `mount[3]` status 66 checkpoint on the Ace 6.
`usermanagerd` created the default and universal personas. `tzinit` then
exited as PID 17 with signal 0 and status 30. On the same iPadOS build,
the E5 logs associated that exit with a missing writable Data volume and
a read-only timezone directory on the system fallback. The KTM photo
shows the process exit status. The failing syscall and path remain
unobserved. See `evidence/ktm/r47-screen/screen-observation.json`.

The initial 21H461 `/private/var` tree is staged read-only from the pinned
original OS volume for a RAM-backed Data seed. The archive includes the
timezone directory and excludes `staged_system_apps`, in line with UniXNU's
Data fixture recipe. Its SHA-256 and source pin are recorded in
`out/storage/ktm-21h461/data-seed-input/original-var.json`.
R48 uses a fresh 128 MiB, case-sensitive APFS seed. An isolated Ubuntu
guest wrote the staged tree, verified a write after a read-only remount,
and removed the test file. `apfsck` and an independent read-only mount
verified the finished filesystem, including the contents, ownership and
modes of all 206 archived entries. Lossless DBRDISK1 packing reduced the
seed to 1,052,768 bytes. See `out/storage/ktm-21h461/data-seed-input/seed.json`.

The R48 host build verifies all 190 RamBlock vtable slots against the
qualified IOStorageFamily ABI and links the driver with persistence
disabled. After IOStorageFamily and the verified SystemOS are ready,
XNU publishes the volatile media, matches its Data UUID and mounts it
read-write at `/private/var` before exec. The loader audit verifies the
packed seed, R47 image identity, original TrustCache, unchanged verified
UFS root policy, and the 512 MiB requested allocation window. R48
host verification is recorded in `logs/ktm-r48-loader-audit.json`.

On the Ace 6, R48 committed main boot mode and executed `mount-phase-2`,
`init-with-data-volume`, and `fixup-mobile-tmp`. The `launchd` output
establishes that the prerequisite kernel read-write mount check returned
success. The original `mount` tool still reported a missing Data volume
in its own discovery path. The last visible panic reports `watchdogd`
PID 144 exiting with a signal-namespace subcode of 5 (`SIGTRAP`). The
photo does not show the userspace fault PC or the `tzinit` exit status.
See `evidence/ktm/r48-screen/screen-observation.json`.

R49 isolates the watchdog daemon failure with a standard `launchd`
development override in a copy of the volatile APFS seed. Only the
root-owned `disabled.plist` for `com.apple.watchdogd` and its migration
marker were added to the filesystem. The firmware, kernel, ADT,
TrustCache, and arguments are identical to R48. APFS readback and
original `launchd` instruction replay exercise the rule and its UID and
label controls. The original `watchdogd` replay traps when service
lookup or open fails on the non-VM path. Those replays substitute OS
APIs. The actual trap site, native watchdog support, and R49 hardware
result remain open. See `logs/ktm-r49-loader-audit.json`.

On the Ace 6, R49 continued running for about twenty minutes. The saved
screen shows repeated APFS `ENOSPC` errors on `disk5s1` from `logd`,
`transparencyd` and other services. The earlier watchdog panic does not
appear in this capture. See `evidence/ktm/r49-screen/screen-observation.json`.

R50 recreates the same RAM Data volume at 512 MiB and requests a 1 GiB
DarwinBoot window. Files, directories, modes, ownership, symlinks and
the volume UUID match the R49 seed. A disposable copy passed a 192 MiB
write, read-only remount and full SHA-256 readback in the isolated
Ubuntu guest. The production loader check verified the packed input,
the one-field ADT change and the preserved R49 kernel, firmware and
TrustCache. See `logs/ktm-r50-loader-audit.json`.

On the Ace 6, R50 reached the launchd early boot completion marker and
showed APFS transactions through xid 202 in a follow-up capture. The console showed repeated
SpringBoard and liveactivitiesd crashes and the corpse limit. This screen
contains no ENOSPC, visible graphical session, or first SpringBoard fault.
See `evidence/ktm/r50-screen/screen-observation.json`.

R51 uses the same kernel, ADT, firmware, TrustCache and packed Data image.
It logs exception events for PIDs up to 250 before deliberately stopping
at a nonzero SpringBoard exit. Video of the text immediately before the
stop can retain the exception and its codes. See
`logs/ktm-r51-loader-audit.json` for the exact payload and argument checks.

The R51 recording shows SpringBoard PID 27 exit with wait status `0x5`.
The matching kernel stack resolves to `handle_breakpoint`,
`exception_triage`, and `postsig_locked`. The deliberate checkpoint
remained visible. The faulting EL0 PC and ESR are absent from the video.
See `evidence/ktm/r51-video/screen-observation.json`.

R52 links the 21H461 MobileFramebuffer and IOSurface interfaces to CPU
presentation through the inherited GOP framebuffer. Its FAT readback
matches R51 for the ADT, TrustCache and 512 MiB packed RAM Data. The
firmware also matches R51. The menu enables CPU presentation and removes
the forced text console and PID 1 traces. SpringBoard still triggers the
exit checkpoint on a nonzero status. See `logs/ktm-r52-loader-audit.json`.
The bootloader accepted the temporary image. Display service publication
and the first frame require device observation.

The R52 photograph shows SpringBoard PID 26 exit with wait status
`0x5`. The matching stack again includes `handle_breakpoint`. The
photograph shows the exit checkpoint and leaves the display service state
unresolved. See `evidence/ktm/r52-screen/screen-observation.json`.

R53 preserves the CPU GOP boot path and stops at SpringBoard's EL0
breakpoint before signal delivery. The panic screen reports the PC, LR,
ESR, dyld shared-region slide, MobileGraphics load status, GOP stage and
retired frame count. Loader and vtable checks are recorded in
`logs/ktm-r53-loader-audit.json`.

`scripts/resolve_ktm_dyld_pc.py` takes the slide and PC from the same
boot, then reads the matching instruction from the verified SystemOS
disk. The command returns the shared-cache image, its UUID and the
surrounding ARM64 disassembly. An address outside the indexed images
returns a null image. The host check resolves the same instruction with
two slide values in `out/host-checks/ktm-21h461-dyld-addresses/resolver-host-check.json`.

The Ace 6 stopped at `0x1b7f7c744` with slide `0x18bac000`. The original
21H461 cache maps that instruction to `brk #0` in FrontBoardServices.
The failure branch in `FBSDisplayMode.m` formats the rejected mode and
passes the message to BaseBoard, which stores it in `__crash_info`.
GOP reached stage 10, MobileGraphics returned 0, and the retired frame
count was 0. See `evidence/ktm/r53-screen/screen-observation.json`.

R54 enables a bounded read of the BaseBoard annotation from the current
SpringBoard task at the same 21H461 breakpoint. The panic screen reports
the copy status, crash message, and GOP counters. The reported mode is
needed to identify which values FrontBoardServices rejected.

R54 copied the complete annotation with status 0. The rejected mode
reports `infxinf@0x (1272x2800/0) 60Hz p3 SDR`. The shipped ADT has
no `display-scale` or `display-rotation` property under `/chosen`.
R55 enables the existing GOP scale publication with two scanout pixels
per point, yielding a 636 by 1400 point layout. The FAT readback audit
confirms that only the menu configuration differs from R54. See
`evidence/ktm/r54-screen/screen-observation.json` and
`logs/ktm-r55-loader-audit.json`.

R55 reached a white Apple logo on Ace 6. The logo remained on screen at
follow-up. Windows did not enumerate an XNU log interface after the user
reconnected the cable. See `evidence/ktm/r55-screen/screen-observation.json`.

R56 keeps the 2x scale and arms a one-shot checkpoint before launching
`launchd`. After 180 seconds its diagnostic screen records the PIDs of
`launchd`, `SpringBoard`, `backboardd` and `Setup`, followed by GOP scale,
frame and swap counters. This reports the state at the checkpoint because
the Apple logo alone leaves the running processes and frame counts unknown.

R56 found launchd PID 1, SpringBoard PID 26 and backboardd PID 56. Setup
was absent from the process list at the checkpoint. GOP reported scale 2,
five accepted swaps, five successful copy calls and five retired frames.
No swaps were rejected. The separate frame content sampler reported 0.
See `evidence/ktm/r56-screen/screen-observation.json`.

At the same checkpoint, R57 reads up to eight user stack addresses from
the first live thread of SpringBoard and backboardd, with each task's
shared cache slide and capture status. These stacks can identify the
frameworks active at the time of the stall.

Resolve each stack with `scripts/resolve_ktm_dyld_pc.py --stack --slide`
and the slide and addresses from that process. Stack mode keeps the
first PC and resolves later return addresses at their call sites. The
function start comes from the original Mach-O table. The symbol name
comes from the same cache if it is available. Host checks used two
slides and are recorded in
`out/host-checks/ktm-21h461-dyld-addresses/stack-resolver-host-check.json`.

R57 sampled SpringBoard in a synchronous XPC receive. The eighth frame's
Objective-C method is `-[BSXPCServiceConnectionMessage sendSynchronouslyWithError:]`.
The backboardd thread was in the CoreFoundation run loop. GOP reported
six retired frames at scale 2 and Setup was absent at the checkpoint.
See `evidence/ktm/r57-screen/wait-analysis.json`.

The original OS volume contains the com.apple.purplebuddy Setup app.
Its code pages and the SpringBoard executable match their signed
CodeDirectories and the original StaticTrustCache. The launch-daemon
directory has a SpringBoard job and no com.apple.purplebuddy job. See
`out/host-checks/ktm-21h461-ui-launch/metadata.json`.

R58 captures up to 24 SpringBoard frames at the same 180-second stop.
It prints the first PC and the stack starting at index 7 when available.
The caller of the BoardServices send method is needed to identify the
request that is delaying the graphical session.

Add `--objc` to stack mode to look up Objective-C implementations by
their exact start address in the original 21H461 cache. The host check
resolves the R57 BoardServices method with two slides and tests method
lists from seven graphical frameworks. See
`out/host-checks/ktm-21h461-dyld-addresses/objc-method-coverage.json`.

R58 reached the embedded display scene setup and sampled SpringBoard
waiting for `MCProfileConnection checkIn` during the wallpaper manager's
initialization. The original ManagedConfiguration connection initializes
with `com.apple.managedconfiguration.profiled`, which launchd assigns to
`/usr/libexec/profiled`. See `evidence/ktm/r58-screen/SpringBoard-stack.json`
and `evidence/ktm/r58-screen/profiled-service.json`.

R59 reports a nonzero profiled exit. At the 180-second checkpoint it
instead records the process and up to eight addresses from each of its
first two live threads if it is present.

R59 sampled profiled alive as PID 131 with three threads. The main
thread was in its Foundation run loop. The second was in `recvfrom`
under `lockdown_set_value`. In the original profiled executable, one
direct call to the matching stub has the captured call site's 4 KiB
page offset. It follows a successful `lockdown_connect` and writes
`kLockdownProhibitAppInstallKey` under `kLockdownRestrictionDomainKey`.
The original `lockdown_connect` uses `/var/run/lockdown.sock`. This
matches the listener declared for `/usr/libexec/lockdownd` in the
original launch job. The server's runtime state and
its relation to the R58 SpringBoard check-in remain unverified.
See `evidence/ktm/r59-screen/profiled-lockdown-call.json` and
`evidence/ktm/r59-screen/T1-stack.json`.

The R60 checkpoint samples the first two lockdownd threads and the
profiled worker after 180 seconds. It also enables the existing
diagnostic for a nonzero lockdownd exit before the checkpoint.
The loader audit verified the packaged kernel and pinned the R60
image for a controlled temporary boot. The remaining FAT files
matched R59. See `logs/ktm-r60-loader-audit.json`.

The original lockdownd executable has 436 verified code pages and a
CodeDirectory in the original StaticTrustCache carried by R60. Its
direct launch dependencies resolve to paths on the original OS volume
or in the original dyld cache index. The source archive for the verified RAM
Data seed includes both `run` and `db/lockdown`. See
`evidence/ktm/r59-screen/lockdownd-host-qualification.json`.

R60 sampled lockdownd (PID 70), profiled (PID 133), and SpringBoard
(PID 27) together after 180 seconds. The main lockdownd thread was
in the `open` system call from `SCPreferencesLock`. Its second
thread was in `workq_kernreturn`. The profiled worker was still in
`recvfrom` under `lockdown_set_value`. The sampled SystemConfiguration
implementation requests `O_EXLOCK`, with `O_NONBLOCK` conditional.
The original lockdownd callsite requests a waiting preferences lock.
The user stack cannot identify the file path or show whether VFS
reached the advisory lock operation. See
`evidence/ktm/r60-screen/wait-analysis.json` and
`evidence/ktm/r60-screen/lockdownd-callsite.json`.

The R61 diagnostic captures the pathname, flags, and phase of a
lockdownd exclusive-lock open. At the 180-second stop, phase 0 means
no matching call was recorded. Phases 1 to 7 indicate entry, vnode
open, vnode authorized, lock policy check, advisory lock call,
advisory lock returned, and syscall returned, respectively.
The R61 loader audit verified the kernel, boot configuration, and final
FAT readback against R60. See `logs/ktm-r61-loader-audit.json`.

The R61 device stopped before the scheduled checkpoint. The fault PC
in the packaged kernel is `copyinstr+0x18`, a store through x3.
The caller in the diagnostic passed x3 as zero, and the phone reported
FAR zero. R62 supplies the required length output and checks that the
linked call passes a stack address. See
`evidence/ktm/r61-screen/screen-observation.json`.

The original SystemConfiguration cache resolves the null preferences
ID to `/Library/Preferences/SystemConfiguration/preferences.plist` and
formats the corresponding lock with `%s-lock`. The original OS
routes `/Library/Preferences` to `/private/var/preferences`. The RAM
Data seed carries the preferences parent, with the SystemConfiguration
subdirectory absent from the seed. This describes the boot inputs.
R61 aborted before observing the live filesystem stage. See
`evidence/ktm/r60-screen/scpreferences-path-inputs.json`.

On ENOENT, the 21H461 SCPreferencesLock implementation can call its
parent-path helper. The helper calls the original `mkdir` stub with mode
0755. With a successful helper result and no authorization connection,
SCPreferencesLock retries the open. The missing initial subdirectory
alone therefore does not account for the observed startup wait.

An isolated Linux guest exercised the exact R62 Data seed with a
disposable disk overlay. The first create returned ENOENT. Creating
the preferences directory allowed the lock file to be opened, locked,
released and locked again. The file was present after a read-only
remount. This verifies the seed under Linux APFS and flock, while
the XNU syscall and lockdownd progress remain device checks. See
`out/host-checks/ktm-r62-apfs-preferences/verification.json`.

R62 reached the 180-second hardware checkpoint. The original
lockdownd thread was still in `SCPreferencesLock` and tracked at
`VNOP_ADVLOCK` with flags 0x221 (write, create, and blocking
exclusive lock). The observed pathname matched the static analysis.
The open had passed vnode authorization and the lock policy check.
R62 did not identify the local or filesystem lock implementation
or a conflicting lock. See `evidence/ktm/r62-screen/screen-observation.json`.

R63 samples which VNOP_ADVLOCK branch is active and where a local
lock stalls. If the local lock code records a conflict, the checkpoint
reports the known POSIX owner or scans live descriptor tables for the
blocking file description. Inherited descriptors can match more than
one process. A zero match can occur when the descriptor is in transit
or no longer present at sampling.

The R63 hardware checkpoint recorded `lf-wait` on the lockdownd
preferences file, with one matching descriptor table in SCHelper
(PID 122). The shipped SCHelper job provides
`com.apple.SystemConfiguration.helper`. Its request dispatcher has
separate operations for lock, commit, apply, unlock and close.
See `evidence/ktm/r63-screen/screen-observation.json` and
`evidence/ktm/r63-screen/schelper-requests.json`.

The original 21H461 demultiplexer maps Mach envelope 22001 to the
preferences dispatcher, which reads the operation at offset 0x44.
Lock and unlock operations share that envelope. See
`evidence/ktm/r63-screen/schelper-requests.json`.

R64 again found SCHelper as the sole matching descriptor holder.
Its first two threads were in Mach receive inside CoreFoundation
run loops. The two standalone call sites resolve to
`CFRunLoopRunInMode` and `CFRunLoopRun` with the same executable slide.
The photo reports three helper threads. All four recorded receives
were from the holder PID itself with Mach ID zero, so the trace
does not identify the preferences client. See
`evidence/ktm/r64-screen/screen-observation.json`.

R65 records sender PID and the preferences operation for successfully
delivered envelope 22001 requests. It retains the most recent
lock request sender independently of the four-entry history.
The checkpoint samples SCHelper's third thread and that sender's main
thread. A delivered lock request alone does not prove which client
successfully acquired the observed lock.

R65 reproduced the lock wait with SCHelper PID 122 as the sole
descriptor match. The most recent lock requester was PID 125.
The last four deliveries were from that PID, in order: apply (105),
synchronize (108), unlock (106) and close (107). Its main thread
was waiting in Mach receive under `-[NSRunLoop(Foundation) run]`.
The third SCHelper thread was parked in `__workq_kernreturn`.
SCHelper reported four threads in this boot, so its fourth thread
is still unsampled. The display retired six frames.

In the verified 21H461 SCHelper binary, operation 106 checks
the session's preferences object and calls `SCPreferencesUnlock`
when the object exists. The failure path records `SCError()`.
Operation 107 releases the preferences object for the addressed session.
The kernel receive trace captures delivery only, with no session
identity or handler result. The next measurement should associate the
requests and replies with the same session and correlate them with
release of the corresponding file lock. See
`evidence/ktm/r65-screen/screen-observation.json`.

R66 enables the lock lifecycle checkpoint with `ktm-ui-backtrace=8`.
It traces requests 102, 103, 106 and 107 using the helper's local session
and reply port names, then associates reply 22101 by helper PID and reply
port. The checkpoint retains the last 32 exchanges. Each reply reports
`S` for the SystemConfiguration result or `M` for a MIG error envelope.
The number after the slash is the Mach send result. A successful send
indicates kernel acceptance. Confirming client receipt requires a separate
observation.

The matching acquisition is reported under `held=`. The comparison uses
the file description, vnode and vnode generation, which stay in the kernel.
The three displayed exchanges use that session when the acquisition is
still in the trace. `f=A` records an advisory lock acquisition result and
`f=U` records an unlock result. `removed=1` confirms that the lock record
was removed, and `same=1` associates the event with the lock seen by the
waiter. A zero sequence under `held=` means the trace could not match an
acquisition, including when it is older than the retained exchanges.
`H3` samples the fourth helper thread when present.

The exact 21H461 `SCPreferencesUnlock` implementation has two paths.
An object with a helper connection sends operation 106 and checks the
returned SystemConfiguration status. The direct path loads the lock FD
at object offset 0x74. If present, it calls `unlink` on the stored lock
path, calls `close` on the FD, sets the field to -1, and returns success.
Neither syscall result controls that success path. The call targets at
0x192477de4 and 0x192477dec were resolved through the verified ARM64 dyld
cache to `_unlink` and `_close`. This explains why an R66 success reply
still needs the matching VFS removal event to verify release. See
`out/host-checks/ktm-21h461-dyld-addresses/scpreferences-lock-unlock.json`.

The ARM64 machine code, packaged image and host fixture are recorded under
`logs/ktm-r66-loader-audit.json` and
`out/host-checks/ktm-gop-schelper-lock-r66-native/lifecycle-fixture.json`.

R66 hardware reached the checkpoint with SCHelper PID 123 as the sole
descriptor match. Its retained acquisition was sequence 1, client PID 82,
helper session name 0x1803, operation 103. The file lock result and the
SystemConfiguration reply status were both zero, and the file identity
matched the lockdownd wait. The journal contained six entries, below the
retention limit, and only the acquisition belonged to that session. The
fourth SCHelper thread was parked in `__workq_kernreturn`. The next
checkpoint needs the requester's name, thread stacks and reply receipt.
See `evidence/ktm/r66-screen/screen-observation.json`.

R67 selects the requester checkpoint with `ktm-ui-backtrace=9`.
It associates the helper's reply with its in-kernel message buffer before
enqueue and records receipt after successful client copyout. The requester
PID and PID version from the request audit token must match the receiving
task, and the reply audit PID must match the helper. The message address
stays in the kernel. `rx=1` means the reply was copied to the requesting
task. It does not establish what the client did with its contents.

`C=` names the requester and reports the receiving thread ID.
`R` samples that thread by ID. If no receipt was observed, it samples the
second thread by index. `C0` samples the first thread by index. Both
samples validate the requester PID version. `last=` shows the newest
recorded operation in the held session when its acquisition can be
matched.

R67 hardware identified CommCenter PID 82. The helper's successful lock
reply was copied to thread 732. That thread later waited in
`SCDynamicStoreNotifyWait` on the IOKit readiness path in
`SCNetworkInterfaceCopyAll`. The original 21H461 consumer registers for
the InterfaceNamer key and checks for `*QUIET*`, `*COMPLETE*` or `*TIMEOUT*`.
The held session showed only the acquisition. The first CommCenter
thread waited in `CFRunLoopRunSpecific`.

The original 21H461 kernelcache includes `com.apple.iokit.IONetworkingFamily`
3.4. Its `IONetworkStack` personality matches `IOResources` after `IOBSD`.
It is absent from the R67 selection. Apple's public InterfaceNamer code
observes this service and contains a timed fallback. R67 stops after 180
seconds, so this test leaves the original fallback and its effect on
GUI boot unobserved. See `evidence/ktm/r67-screen/screen-observation.json`
and [Apple's InterfaceNamer source](https://github.com/apple-oss-distributions/configd/blob/main/Plugins/InterfaceNamer/ifnamer.c).

A host prelink trial using the R67 native kernel added only the original
`IONetworkingFamily` module. The candidate preserves the original component
executable bytes and has no binding protection mismatches. The next device
candidate must verify the service is published and its producer reaches
InterfaceNamer readiness. See
`out/host-checks/ktm-networking-r67-feasibility/feasibility.json`.

R68 adds the original `IONetworkingFamily` and uses
`ktm-load-network-family=1` to load and match it after XNU publishes
`IOBSD`. At 360 seconds it samples whether the family loaded, whether
`IONetworkStack` matched, and the IOService root busy count. If
`lockdownd` is still in the recorded advisory lock wait, `KTM SCNET`
shows these fields alongside the held session and requester stack.
Otherwise the checkpoint logs the snapshot and continues booting.
The test retains the original InterfaceNamer notification and timeout paths.
The verified 21H461 `configd` stores 300 seconds as its stack wait default
and 240 seconds as its quiet wait default. See
`evidence/ktm/r67-screen/interface-namer-timers.json`.
The linked startup order, original kext personality, and packaged boot
image are recorded in `logs/ktm-r68-loader-audit.json`.

The final R68 prelink was also checked at the original
`IONetworkStack` vtable. Slot 86 resolves to the original start code.
The code watches `IONetworkInterface`, sets the
`IONetworkStackUserClient` class property, and calls
`IOService::registerService`. The property and publication virtual
calls resolve to the expected native functions. A live SCNET snapshot
with `stack=1` proves the service matched. Client opening and the
InterfaceNamer state notification remain separate runtime observations.
See `out/host-checks/ktm-gop-network-stack-r68-prelink/network-stack-start.json`.

R69 uses `ktm-load-network-family=2` and the same original kext. The
`KTM NETUI` screen at 360 seconds records the load phase (0 before load,
1 in progress, 2 returned), the loader status, and the IOKit root busy
count. Its `net` bitmask records observed `IONetworkStack` events.
Bit 0 is entry to start, bit 1 is successful return, bit 2 is unsuccessful
return, and bit 3 is entry into the IOKit matched state. These events
are cumulative and do not measure InterfaceNamer readiness.

The second line reports whether `lockdownd` completed an exclusive
open of the SystemConfiguration preferences lock (`prefok`), whether
the currently tracked operation concerns that lock (`trackedpref`),
and the tracked open phase, error, and current lock stage. The screen
also records the SpringBoard main-thread stack, relevant process IDs,
and retired display frames. The callback stops the diagnostic boot
after collecting the snapshot, regardless of the lock state.

The R69 prelink retains the 508-byte IONetworkStack start body from R68.
The three vtable slots were read back from the R69 image and match
the original start function and the R69 setProperty and registerService
targets. See `out/host-checks/ktm-gop-network-ui-r69-prelink/network-stack-start.json`.

The R69 device reached the NETUI checkpoint. The original network stack
returned success and matched with the IOKit root busy count at zero.
`lockdownd` previously completed its exclusive preferences lock open.
SpringBoard's main thread was initializing `SBHIconManager` when it
entered `-[CHSChronoServicesConnection _subscribeToExtensions]` and
waited in a synchronous BoardServices XPC send. The stock 21H461
`com.apple.chronod` job declares `com.apple.chronoservices` and
`com.apple.chrono.widgetcenterconnection`. The server's running state
and the outstanding request's destination and progress still need
device evidence. See `evidence/ktm/r69-screen/screen-observation.json`
and `evidence/ktm/r69-screen/chrono-launch-jobs.json`.

R71 extends the late NETUI snapshot with `chronod`'s PID, committed exit
count, last wait status and exit reason, and the first two thread stacks.
If `chronod` is absent, the stack lines identify and sample `launchd`
instead. The network and SpringBoard fields remain available for comparison
against R69. The original launchd job and OS files are preserved. The
image and loader check are recorded in `logs/ktm-r71-loader-audit.json`.

The R72 USB record shows `chronod` running as PID 92 with five threads
and zero committed exits. The SpringBoard stack matches the R69 wait.
Chronod's main-thread snapshot ends in a synchronous BoardServices XPC
request. The first secondary thread is in the workqueue wait syscall.
The eight-frame sample does not identify the main thread's request
origin or destination. See `evidence/ktm/r72-xnu-usb/verification.json`
and `evidence/ktm/r72-xnu-usb/C0-stack.json`.

R73 captured a deeper chronod stack through USB. The main thread is
initializing ActivityKit's `ActivityFrequentUpdatesObservationClient`
on the same synchronous path observed in R72. At the sampled call site,
ActivityKit passes the Objective-C selector
`activitiesExceedingReducedPushBudget`. The original cache includes
its implementation on SessionCore's
`PushFrequentUpdatesObservationServer`. The original launchd job assigns
`com.apple.sessionservices` to `liveactivitiesd`. See
`evidence/ktm/r73-xnu-usb/verification.json`.

R74 captures the live PID and main stack, committed exit count and
latest exit reason, and first observed EL0 breakpoint for
`liveactivitiesd`. The kernel records the breakpoint before normal
exception delivery. The other thread and network diagnostics are
still exported at the delayed checkpoint. See
`logs/ktm-r74-loader-audit.json`.
