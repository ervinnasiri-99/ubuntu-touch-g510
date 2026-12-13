# Ubuntu Touch 24.04 (Halium 12 / Lomiri) for General Mobile GM 21 Plus (`G510`)

Full hardware-accelerated **Ubuntu Touch 24.04 (Noble / Lomiri)** port on **Halium 12** for the **General Mobile GM 21 Plus** (`G510`, board `k65v1_64_bsp`, MediaTek `MT6765G` Helio G37, PowerVR Rogue GE8320 `1.13@5776728`, 4 GiB RAM, 64 GB eMMC), engineered by **Ervin**.

## Repositories
- **Device Adaptation, Overlay & Control Center:** [ervinnasiri-99/ubuntu-touch-g510](https://github.com/ervinnasiri-99/ubuntu-touch-g510)
- **Custom Linux `4.19.191` Kernel (GPU OC, CPU Turbo, Wi-Fi/BT fixes):** [ervinnasiri-99/kernel_general_mt6765](https://github.com/ervinnasiri-99/kernel_general_mt6765)

---

## Hardware Status (Verified Live on Physical G510)

| Subsystem | Status | Notes |
|---|---|---|
| **Display (`720×1600` Novatek NT36525 DSI)** | Working (~60 FPS) | `nt36525_hdp_dsi_vdo_boe_drip_incell`, `lcm_fps=59.43 Hz`, `vsync_drop=0` |
| **GPU (PowerVR Rogue GE8320)** | **Working (60 FPS HW Accel)** | `OpenGL ES 3.2 build 1.13@5776728`, `HWR=0`, `SLR=0`, HW Rascal/Dust APM active |
| **Touchscreen (Novatek NT36525B SPI0)** | Working | Smooth multi-touch in Lomiri UI |
| **Wi-Fi (`MT6631` CONNSYS `soc1_0`)** | **Working (2.4 & 5 GHz)** | `wlan0` dual-band up to 270 Mbit/s, zero EMI MPU violations |
| **Bluetooth (`MT6631` + `bluebinder`)** | **Working** | `/dev/vhci` (`CONFIG_BT_HCIVHCI=y`) + `bluebinder` + `hci0` active |
| **Backlight (`MT6370` BLED)** | Working | `/sys/class/leds/lcd-backlight` |
| **Battery & Charging (`CW2015` + `MT6370`)** | Working | Live percentage, temperature, and programmable smart charge limit |
| **USB Networking (RNDIS / ConfigFS)** | Working | SSH over USB + `g510-gadget` ConfigFS support |
| **2 GiB LZ4 zRAM** | Working | `g510-zram.service` (`/dev/zram0`, `swappiness=100`) |
| **G510 Control Center (OC / UV / Charge Limit)** | **Working** | Native Lomiri QML app + static ARM64 `g510-perfd` daemon (`127.0.0.1:18510`) |

---

## Key Reverse-Engineering & Bring-Up Breakthroughs

1. **PowerVR Rogue GE8320 `rgx.fw` 4-Byte ABI Alignment Fix:**
   Disassembly of G510's stock Android 12 microMIPS firmware (`rgx.fw`, `1.13@5776728`) revealed that MediaTek backported `IMG_BOOL bGeomOOMDisabled` into `RGXFWIF_FWCOMMONCONTEXT`, shifting `eDM` from offset `104` (`0x68`) to **`108` (`0x6c`)** while leaving `sizeof(RGXFWIF_FWCOMMONCONTEXT) == 160` unchanged due to `RGXFW_ALIGN` on `ui64WaitSignalAddress`. Restoring `bGeomOOMDisabled` + `MTK_USE_HW_APM` (`MTKInitHWAPM`) unlocked full 60 FPS hardware-accelerated Lomiri rendering (`HWR=0`, `SLR=0`).
2. **MT6765G `wlan_drv_gen4m.ko` EMI MPU Fix:**
   Stock `mt6768` platform glue mapped Wi-Fi DMA onto EMI MPU region `29` (conflicting with GPS on MT6765), causing `MT6765_M7_AXI_MST_CONNSYS_WIFI_PDMA` read violations at `0xbf002000`. Creating dedicated `plat/mt6765/plat_priv.c` with free EMI MPU region `24` and MT6765 firmware flavor (`WIFI_RAM_CODE_soc1_0_1_1.bin`) brought up dual-band 2.4/5 GHz `wlan0` cleanly.
3. **Halium 12 Android LXC Stability & Bluetooth:**
   Added `vndservicemanager.rc` Halium overlay fix, `70-g510.rules` permissions for MediaTek display/sync/CONNSYS nodes, and `CONFIG_BT_HCIVHCI=y` for `bluebinder` -> `hci0`.

---

## G510 Control Center & Performance Profiles

Included in this repo ([g510_perfd.c](tools/g510-perfd/g510_perfd.c) + [main.qml](overlay/system/usr/share/g510-control/main.qml)):
- **5-OPP GPU Table (`MT6765G` segment 3):** `850 MHz (0.825V)` / `800 MHz (0.800V)` / `680 MHz (-37.5 mV UV)` / `500 MHz (-25 mV UV)` / `400 MHz (-25 mV UV)` controlled live via `/proc/gpufreq/gpufreq_max_freq`.
- **CPU Turbo + Live EEM v2 Undervolt:** `/proc/cpufreq/cpufreq_turbo_khz` (up to `2.50 GHz` Big / `2.00 GHz` Little) + `/proc/eem/EEM_DET_*/eem_offset` (`0` to `-37.5 mV`).
- **4 One-Tap Presets:** `Pil Tasarrufu` (400 MHz GPU), `Dengeli UV` (680 MHz, -25 mV), `Performans` (800 MHz GPU + 2.45 GHz CPU), `Extreme OC` (850 MHz GPU + 2.50 GHz CPU).
- **MT6370 Smart Charge Limit:** Configurable `80% / 85% / 90% / Off` battery health limiter.

---

## Custom Boot Splash Preview

![G510 Ubuntu Touch Boot Logo](assets/g510-boot-logo-ubuntu-touch.png)

---

## Roadmap
- [x] Phase 1: Clean `4.19.191` kernel + Ubuntu Touch 24.04 Halium 12 boot + Touch/Backlight/Battery
- [x] Phase 2: 60 FPS PowerVR GE8320 Lomiri UI + Dual-band Wi-Fi + Bluetooth
- [x] Phase 3: GPU/CPU Overclock, EEM Undervolt, 2 GiB LZ4 zRAM, Smart Charge Limit & Native Lomiri Control Center App
- [ ] Phase 4: Graphical Multi-OS Boot Selector (Volume Up/Down), **postmarketOS** port, **Windows ARM64** bring-up, Docker/Kali & Waydroid
