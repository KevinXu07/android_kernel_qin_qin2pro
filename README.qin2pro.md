# Qin 2 Pro (s9863a1h10) kernel for LineageOS 24

Linux 4.14.199 arm64 for the DuoQin Qin 2 Pro (Unisoc SC9863A / SharkL3), based
on the branch `R-11-release-RONS` of
https://github.com/MotorolaMobilityLLC/kernel-sprd.

| Branch | For |
| --- | --- |
| `lineage-24.0` | LineageOS 24 (Android 17), built with Clang |
| `qin2pro-bringup` | LineageOS 19.1, built with GCC 4.9 |

What works on the phone is listed in the README of the device tree,
`android_device_qin_qin2pro`.

## Build

The LineageOS build compiles the kernel with `lineage_qin2pro_defconfig`
(`m kernel`). Boot and recovery images are made by `tools/mkboot.py` of the
device tree.

The GPU, Wi-Fi, Bluetooth and FM modules are prebuilt in the vendor tree. Their
sources are in https://github.com/KevinXu07/android_kernel_modules_qin2pro_wcn and
https://github.com/KevinXu07/android_kernel_modules_qin2pro_gpu. Check
them with `tools/check_module_crc.py` of the device tree after every change of
the configuration or of a structure. Modules for one branch do not load on the
other.

## Device tree

The kernel ignores the device tree of the bootloader and uses
`arch/arm64/kernel/qin2pro_merged.dtb`, which is part of the image. Its source is
`qin2pro-dtb/merged-qin414.dts`. After a change:

```sh
python3 qin2pro-dtb/make_dtb.py --output arch/arm64/kernel/qin2pro_merged.dtb
touch arch/arm64/kernel/qin2pro_embedded_dtb.S
```

Without the `touch` the build keeps the old device tree. `bootargs` in this file
is the kernel command line, including the SELinux mode. From the bootloader come
only the values listed in `qin2pro_runtime_prefix()` in
`arch/arm64/kernel/setup.c`, such as the boot mode and `calibration=`. `make_dtb_legacy.py` is kept for reference.

## Changes for this phone

- **BPF**: `kernel/bpf` and what belongs to it are at the level of 5.10, which
  Android 17 needs.
- **Boot watchdog** (`qin_wd` in `init/main.c`): a start that has not created
  `/dev/qin_boot_ok` after 12 minutes ends in recovery, and recovery has
  3 minutes before the phone starts Android. `qin_wd_secs=` changes the limit.
  The log is kept in pstore.
- **CPU idle** (`kernel/smp.c`): an interrupt that arrives while the firmware
  powers a CPU down sometimes does not wake it. A CPU that waits for another one
  asks again after 3 ms; without that, a start could hang on the first screen.
  `/sys/module/smp/parameters/asked_again` counts it.
- **Display** (`drivers/gpu/drm/sprd`): RM67191 panel, 576 x 1440 at 59.97 Hz.
  Compressed GPU buffers (FBCDC) are not supported by the display controller.
- **GPU**: PowerVR GE8322 with firmware 22.86.104.218 inside the kernel.
- **Trusty**: matches the ABI of the secure OS from 2019.
- **Audio**: driver for the AW87339 amplifiers. The earpiece and the speaker
  used in calls depend on it.
- **Sensors**: the sensor hub has the names and paths that the stock HAL of
  Android 9 expects.
- **Battery**: NTC table, stock temperature limits and checks for wrong values
  left by the recovery.
