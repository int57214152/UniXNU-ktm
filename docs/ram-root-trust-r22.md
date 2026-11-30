# R22 RAM root engineering trust

R21 reached PID 1 exec and reported `EXEC_EXIT_REASON_SECURITY_POLICY`.
Its local fixture had a valid ad-hoc CodeDirectory on the host. Its cdhash
was absent from the supplied TrustCache.

R22 tests this missing input using UniXNU's existing
`trust-append-module.py`. The two original `21H461` modules are preserved
byte for byte. A third version-2 engineering module carries one SHA-256
cdhash derived from the R21 fixture's CodeDirectory. The built kernel's
`trust_cache_runtime_init` enables engineering modules, as confirmed by
the runtime flag initialization in its ARM64 code.

The loader audit independently derived the cdhash from the packaged
fixture, compared both original modules against R21, and verified the
single engineering entry. R21 and R22 share the same UEFI FD, kernel,
ADT, RAMDisk and kernel arguments. The manual menu title is
`KTM R22 CPU0 RAM root trust test`. FAT CRC32 is `2A09818B`.
The boot image is `out/boot/ktm-ram-root-trust-r22/boot.img` with SHA-256
`c230545bc5e5b52d6f24db2cc7e5479318fc89e836732f658f8bff6f935b05bc`.

Reproduction from the parent workspace in WSL:

```sh
python3 scripts/build_ktm_ram_root.py --owner-trust
python3 scripts/audit_ktm_r19_loader.py --owner-trust
```

One temporary boot reached the UniXNU menu. The 20,673-byte USB snapshot
passed CRC and SHA-256 verification, and the phone reported FAT CRC32
`2A09818B`. The log and receipt are in `evidence/ktm/r22-preentry/`.
The user selected R22 and reported green, blue and magenta bars over the
retained menu. The supplied photo shows DarwinBoot's handoff text. The
observation contains no panic or direct PID 1 checkpoint. The static fixture
waits in a loop after its syscalls and has no graphical output. The photo and
receipt are in `evidence/ktm/r22-screen/`.
