# R21 RAM root

R20 reached `IOFindBSDRoot` and panicked before `vfs_mountroot`. R21 uses
DarwinBoot's RAMDisk handoff and selects `rd=md0` with the R20 kernel, UEFI FD
and original TrustCache. The manual entry is `KTM R21 CPU0 RAM root`.

The RAMDisk carries the existing UniXNU native-user assembly fixture.
WSL LLVM 18 resolves its local references. The board builder supplies a
static ARM64 thread entry and recalculates the fixture's ad-hoc CodeDirectory
hashes. FAT readback verified the thread entry, 13 signing-page hashes and
the absence of a dyld dependency. The original TrustCache does not include
the fixture cdhash, so kernel execution of the fixture is unverified.

The host audit ran DarwinBoot's ADT, TrustCache and RAMDisk validators against
the packaged inputs. The raw RAMDisk is 50,048 bytes and its allocation is
53,248 bytes. The generated ADT contains one zeroed RAMDisk placeholder for
DarwinBoot to fill. All five FAT files were read back and verified.

`out/boot/ktm-ram-root-r21/boot.img` has SHA-256
`c1166cd5857556ab7978c0f1418d06a969bf93753c9190f56cc71f71725e9958`.
The FAT CRC32 is `EE438200`. Reproduction from the parent workspace in WSL:

```sh
python3 scripts/build_ktm_ram_root.py
python3 scripts/audit_ktm_r19_loader.py --ram-root
```

The Android firmware and fastboot checks passed. One temporary boot reached
the UniXNU menu, and the 20,673-byte USB snapshot passed CRC and SHA-256
verification. The device reported FAT CRC32 `EE438200`. The workspace
contains the log and receipt in `evidence/ktm/r21-preentry/`.

Manual XNU entry reached PID 1 exec. The R21 photograph shows
`unexpected SIGKILL of launchd` with namespace 9 and code 0x8.
The XNU reason definitions identify `OS_REASON_EXEC` and
`EXEC_EXIT_REASON_SECURITY_POLICY`. The symbolized stack includes
`process_signature`, `__mac_execve` and `load_init_program_at_path`.
This places the failure after the RAM root mounted and before the fixture's
first observed user instruction. The fixture cdhash is absent from the
supplied original TrustCache. The panic alone leaves the exact policy
predicate unresolved. The photograph and symbolized stack are in
`evidence/ktm/r21-panic/`.
