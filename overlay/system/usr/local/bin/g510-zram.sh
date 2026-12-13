#!/bin/sh
# General Mobile GM 21 Plus (G510 / MT6765G) zRAM, I/O & TCP tuning
set -u

ZRAM_DEV="/dev/zram0"
ZRAM_SYS="/sys/block/zram0"
ZRAM_SIZE="2147483648"

if [ ! -d "$ZRAM_SYS" ]; then
    modprobe zram num_devices=1 2>/dev/null || true
fi

if [ -d "$ZRAM_SYS" ]; then
    swapoff "$ZRAM_DEV" 2>/dev/null || true
    echo 1 > "$ZRAM_SYS/reset" 2>/dev/null || true

    if ! echo lz4 > "$ZRAM_SYS/comp_algorithm" 2>/dev/null; then
        echo lzo-rle > "$ZRAM_SYS/comp_algorithm" 2>/dev/null || true
    fi

    echo "$ZRAM_SIZE" > "$ZRAM_SYS/disksize"
    mkswap "$ZRAM_DEV" >/dev/null 2>&1 || true
    swapon -p 100 "$ZRAM_DEV" 2>/dev/null || true
fi

sysctl -w vm.swappiness=100 vm.page-cluster=0 >/dev/null 2>&1 || true

# Storage I/O scheduler on eMMC (bfq -> mq-deadline fallback)
if [ -w /sys/block/mmcblk0/queue/scheduler ]; then
    if ! echo bfq > /sys/block/mmcblk0/queue/scheduler 2>/dev/null; then
        echo mq-deadline > /sys/block/mmcblk0/queue/scheduler 2>/dev/null || true
    fi
fi

# TCP congestion control (bbr -> cubic fallback)
modprobe tcp_bbr 2>/dev/null || true
if ! sysctl -w net.ipv4.tcp_congestion_control=bbr >/dev/null 2>&1; then
    sysctl -w net.ipv4.tcp_congestion_control=cubic >/dev/null 2>&1 || true
fi

exit 0
