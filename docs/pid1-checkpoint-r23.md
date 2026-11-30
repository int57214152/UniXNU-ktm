# R23 PID 1 checkpoint

R22 displayed the early XNU bars over the retained menu. Its fixture loops
after its system calls without drawing, so the screen left PID 1 execution
unresolved. R23 replaces that fixture with a test that checks `getpid()`
and `hw.pagesize`, then exits. The existing DEVELOPMENT boot argument
`panic_on_error_exit=launchd` renders the encoded exit status on screen.

| Screen code | Result |
| --- | --- |
| `0x5a00` | The fixture observed PID 1 and a page size of 4096 bytes. |
| `0x5100` | The PID check failed. |
| `0x5200` | The page-size check failed. |

The host audit verified the three syscall sites in the FAT readback, the
13 CodeDirectory page hashes, the single engineering cdhash entry, and the
DarwinBoot ADT and RAMDisk checks. The image uses the R22 kernel, UEFI FD,
ADT and original TrustCache modules. The engineering module lists the R23
fixture. The menu entry is `KTM R23 PID 1 checkpoint`.

`out/boot/ktm-pid1-checkpoint-r23/boot.img` has FAT CRC32 `4990FFC9`
and SHA-256 `9314c742018b57a1b950b08a27330282b9708b7df380931d5b4b5b5484764d47`.
Reproduction in WSL:

```sh
python3 scripts/build_ktm_ram_root.py --pid1-checkpoint
python3 scripts/audit_ktm_r19_loader.py --pid1-checkpoint
```

The temporary boot reached the UniXNU menu. The pre-entry USB log passed
CRC and SHA-256 verification, and the phone reported FAT CRC32 `4990FFC9`.
After manual entry the user read `0x5a00` on the phone. This is the exit
path reached after the fixture observed PID 1 and a 4096-byte page size.
The workspace holds the USB receipt in `evidence/ktm/r23-preentry/` and
the user-reported screen result in `evidence/ktm/r23-pid1/observation.json`.
