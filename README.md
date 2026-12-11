# Ubuntu Touch (Halium 12 / Lomiri) for General Mobile GM 21 Plus (`G510`)

Adaptation tree, Halium 12 `deviceinfo`, stock hardware reference config, and build/packaging scripts for **General Mobile GM 21 Plus** (`G510`, board `k65v1_64_bsp`, MediaTek `MT6765G` Helio G37, PowerVR Rogue GE8320 `m1.11ED5425693`, 4 GB RAM, 64 GB eMMC).

## Repositories
- **Adaptation & Build Scripts:** `https://github.com/ervinnasiri-99/ubuntu-touch-g510`
- **Clean Linux `4.19.191` Kernel:** `https://github.com/ervinnasiri-99/kernel_general_mt6765`

## Goals
1. Clean from-scratch `Linux 4.19.191` kernel matching G510's Android 12 (`SP1A.210812.016`) `/vendor` ABI (`rgx doma m1.11ED5425693`, `NT36525B` LCM/SPI touch, `MT6357`, `MT6370`, `CW2015`, `MT6631` CONNSYS).
2. **Ubuntu Touch (Lomiri)** on **Halium 12** (`libhybris` hardware-accelerated PowerVR GE8320 GPU, Wi-Fi, Bluetooth, audio, touch, brightness, charging).
3. **Performance & Battery:** CPU/GPU overclock, MT6357 undervolt, zRAM LZ4/ZSTD, MT6370 80% smart charge limit, `g510-perf` profiles.
4. **Power-User / Dev / Pentest:** Full Docker/Podman + Kali Linux container, USB Gadget ConfigFS (HID/BadUSB, RNDIS, Mass Storage ISO boot), and Waydroid.
