# Input audit

Observed device: PLQ110 / OP6113L1, project 24851, SM8750 revision 2.0,
Adreno830v2, eight CPU affinities 0, 0x100..0x500, 0x10000, 0x10100.
The runtime DT boot arguments record verifiedbootstate=orange. Android
properties reported locked/green, so those properties are not authoritative.

Selected panel: AA605_P_7_A0020, reported size 1272x2800. Touch is
Synaptics S3910 via the Oplus HBP stack; the legacy TCM node is disabled.
The active HBP node reports 20352x44800 coordinates, IRQ GPIO 162 and
1.8 V VDDI. Firmware, protocol and complete rail/reset sequencing still
require driver-level validation.

GICv3 distributor: 0x16000000/0x10000; redistributors:
0x16080000/0x200000, stride 0x40000. PSCI method: smc.
The timer DT reports 19200000 Hz. UFS controller: 0x1d84000/0x3000.

Android boot header is v4, with no ramdisk in boot. Each vendor_boot carries
13 base DTBs and each dtbo partition has 10 overlays. The active B-slot set
must stay together. Captured SoC 618/revision 2 and PCB 0x28 uniquely select
B-slot base 02 and overlay 05. Nine duplicate overlay symbol properties resolve
to identical final paths; a host-only derivative normalizes those symbols and
preserves all other overlay properties. With root board selectors copied from
the selected overlay, 25003 static properties match the captured runtime tree.
The remaining four differences are three runtime-removed Oplus selector
properties and the SCM compatible string. Dynamic memory/chosen data are
excluded. This comparison does not qualify the derivative for device boot.

The factory UEFI configuration is embedded in xbl_config_b at offset 0x8708:
FDT SHA256 ba320f54e2dddd073b125237b687adaf8feea7ba1144435e8844a55356074ce3.
It describes UEFI_FD at 0xa7000000/0x400000 and display reserve at
0xfc800000/0x2b00000. A Mu firmware's relocation, stack, heap and descriptor
attributes must be reconciled with this map before a temporary boot.

No UniXNU capability is device-verified. All device observations above were
made under the existing Android/KernelSU installation.
