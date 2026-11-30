# R18 pre-IOKit source-provider initialization

2026-11-07. Source rebuilt; host/final-artifact checks and device pre-entry
USB/FAT checks passed. Device progressed beyond the prior SHA1 fault to the
missing Image4 interface check; phone-key feedback is pending. This addresses
R17's null g_crypto_funcs read during platform UUID SHA1.

## Dependency and ordering change

The provider runs its full default fipspost_post before registering crypto KPIs,
then registers dynamic sysctls and installs the kernel PRNG. VM/kalloc, locks,
scheduler services, thread calls and static sysctls must therefore be ready.
SYSCTL has LAST-rank callbacks too, so the fix does not rely on relative order
among callbacks with equal ranks.

The arm64 profile adds source-corecrypto14-pre-iokit.patch immediately after
the existing source-corecrypto14-bootstrap patch. It makes the bootstrap an
internal declared function, removes its EARLY_BOOT startup entry, and invokes
it explicitly once after complete SYSCTL dispatch and before PE_init_iokit.
The normal full corecrypto_kext_start remains intact. Failed initialization,
non-default fips_mode and missing function registration remain fatal; no crypto
implementation or selftest is substituted. Referenced corecrypto source stays
unchanged at 11fba65b12d8830630e248dfa8344caf8b065f26.

62 patches applied in order to the pinned XNU source. The rebuilt native kernel
has zero undefined symbols and passes the existing Mach-O/entry/segment audit.
Binary inspection, repeated on the final diagnostic kernel, confirms:

| Event | Call-site VA |
| --- | --- |
| SYSCTL dispatch | fffffff0072d85b0 |
| source provider | fffffff0072d8634 |
| PE_init_iokit | fffffff0072d8670 |
| EARLY_BOOT dispatch | fffffff0072d8680 |

The old provider startup-entry symbol is absent. Within corecrypto_kext_start,
the compiled calls remain full POST → register_crypto_functions →
register_and_init_prng, at fffffff007a00fc4, fffffff007a01260 and
fffffff007a01950 respectively. This proves code ordering; runtime POST/provider
success is still unverified.

## Phone-key repair

The USB interface probe and export tool now accept any nonzero input key for
return/cancellation and label Volume/Power controls. Advanced Logger accepts
SCAN_RIGHT/SCAN_SUSPEND for phone Power while retaining Volume speed control.
The confirmation dialog accepts the same Power codes as the main menu. These
repairs are compiled into the FD and final extracted modules match the build.
Actual button behavior still needs the device test. Temporary shared-menu/QR
source patches are reversed after building.

## Exact candidate

- Boot image: 70279168 bytes, SHA256
  `12dcbd194ef89ee87beea1c8e01485ad8c69a9ae551e9d77ae855529597ce6c2`.
- FD: `a53e13a0ccc963066c49ebe98ce921bfed3e536a21e894888e122bc2aed9a657`.
- Raw native kernel: `e48be9f5116886baa69c56d0dd49dc786a18022ca042d506e2f06c2ce8669cbd`.
- Diagnostic kernel: `7bc8a9a538bca4e94ee5774ed95516e2dcbe662802a5f4f0831f942450d5cab2`.
- FAT: `2acf23db6b2d8451308f773678d1e2fbed52a6521920d2e1733de4156f29893f`.
- Unchanged audited ADT: `269a3b8df8fb7229280c1a7f175a4fc536f8ae8cd33e21206bc92048efd13337`.
- Arguments: `-v serial=0 cpus=1 kt_fixed_zones=248`.

The native type metadata was reanalyzed; 1123 retained fixed views still fit
the 32-slot bound with budget 248. Entry/MMU/panic probes operate on a copy.
The source-provider POST HMAC is resealed after the final text changes and
independently verified. All three FAT files pass extraction/hash checks, the
envelope decodes, and the v3 boot builder verifies every packed part.

The four own-device SPMI/PMIC/UFS/charger PE hashes are unchanged. RAMdisk
ownership/envelope logic is unchanged. Native UFS/GPU/PMGR and root/Data remain
disabled/absent, and board.example stays true. Menu default is exit with no
working-input countdown; XNU entry is selected manually as KTM R18 CPU0 XNU entry.

Base revisions remain UniXNU c1ecc5b74c9dc4ced13bcfbd81a2c3998025a5e5,
Mu 6b3d90b79e191e08171bfedd3980234a7e49d340 and SM8750
669bceeaadc298e085f33d393c941eaca9e2c08c, with archived local patches. The ordering
fix is owned by the common arm64 profile, not copied as an SM8750 hardware rule.

## Reproduction and next checkpoint

Parent-workspace scripts: prepare_ktm_crypto_order.py,
audit_ktm_kernel_patches.py, build_ktm_kernel_host.py,
audit_ktm_crypto_order.py [--diagnostic], analyze_ktm_kalloc_policy.py
--current-kernel, prepare_ktm_modal_keys.py, build_ktm_firmware_host.py,
verify_ktm_payload_fv.py --label r18 --phone-keys and
build_ktm_xnu_entry_probe.py --crypto-order-test.

Receipts: logs/ktm-r18-crypto-order-source.json,
ktm-r18-crypto-order-binary.json, ktm-r18-diagnostic-crypto-order.json,
ktm-r18-kalloc-policy.json and ktm-r18-fv-verification.json. Exact image and
source snapshots: out/boot/ktm-crypto-order-r18/ in the parent workspace.

After fresh Android preflight and recording readiness, temporarily boot once.
First receive the UEFI USB snapshot and verify the phone buttons return from
Tools, then manually select the XNU entry. Capture full POST failure text or
the next kernel checkpoint; the current USB exporter ends at ExitBootServices.
No runtime selftest, SHA1 UUID or later kernel success is implied by host checks.

## Device pre-entry receipt

Fresh identity/firmware/slot/unlock/image checks passed and temporary boot
completed in 2.010 seconds. USB snapshot
ktm-uefi-usb-20261107-182034-0000000037f89d73.log is 20673 bytes, CRC c5231fee,
SHA256 4908388f7d1fba79accba9c7491ab647ea370af79c53831de16cc6f67b62e99e.
Acknowledgement and independent saved-file checks passed. Source/copy FAT CRC
C3EE6F9D matches the host; owned BlockIo and external three-entry config passed.
User has been asked to test Volume return from the interface probe, then select
the XNU entry once while recording. The resulting IMG_1999.jpeg reaches
trust_cache_runtime_init at kern_trustcache.c:472, after the mandatory full
provider success path and IOKit. See [Image4/prelink preparation](image4-prelink-preparation.md)
for the exact evidence and subsequent host-only work. Modal-key feedback remains
unconfirmed; no additional device boot has been arranged.
