#!/bin/sh
# General Mobile GM 21 Plus (G510 / MT6765G) WMT Wi-Fi & Bluetooth bring-up
set -u

# 1. Symlink Android vendor firmware into /lib/firmware
if [ -d /android/vendor/firmware ]; then
    mkdir -p /lib/firmware
    for fw in /android/vendor/firmware/*; do
        [ -e "$fw" ] || continue
        base="$(basename "$fw")"
        if [ ! -e "/lib/firmware/$base" ]; then
            ln -sf "$fw" "/lib/firmware/$base" 2>/dev/null || true
        fi
    done
    # MT6765G gen4m driver requests WIFI_RAM_CODE_soc1_0_1a_1.bin
    if [ -e /android/vendor/firmware/WIFI_RAM_CODE_soc1_0_1_1.bin ]; then
        ln -sf /android/vendor/firmware/WIFI_RAM_CODE_soc1_0_1_1.bin /lib/firmware/WIFI_RAM_CODE_soc1_0_1a_1.bin 2>/dev/null || true
        ln -sf /android/vendor/firmware/WIFI_RAM_CODE_soc1_0_1_1.bin /lib/firmware/WIFI_RAM_CODE_soc1_0.bin 2>/dev/null || true
    fi
fi

# 2. Ensure wmt_loader / wmt_launcher ran in Android LXC if /dev/stpwmt is absent
if [ ! -e /dev/stpwmt ]; then
    if command -v lxc-attach >/dev/null 2>&1; then
        lxc-attach -n android -- /vendor/bin/wmt_loader >/dev/null 2>&1 || true
    fi
fi

if command -v lxc-attach >/dev/null 2>&1; then
    if ! pgrep -f wmt_launcher >/dev/null 2>&1; then
        lxc-attach -n android -- sh -c '/vendor/bin/wmt_launcher -p /vendor/firmware/ &' >/dev/null 2>&1 || true
    fi
fi

# 3. Wait up to 15s for /dev/wmtWifi to appear
i=0
while [ ! -e /dev/wmtWifi ] && [ "$i" -lt 15 ]; do
    sleep 1
    i=$((i + 1))
done

# 4. Trigger wlan0 creation (retry up to 3 times)
if [ -w /dev/wmtWifi ]; then
    attempt=0
    while [ ! -d /sys/class/net/wlan0 ] && [ "$attempt" -lt 3 ]; do
        echo 1 > /dev/wmtWifi 2>/dev/null || true
        sleep 2
        attempt=$((attempt + 1))
    done
fi

# 5. Restart bluebinder if Bluetooth STP device is present
if [ -e /dev/stpbt ]; then
    if command -v systemctl >/dev/null 2>&1; then
        systemctl enable bluebinder.service >/dev/null 2>&1 || true
        systemctl restart bluebinder.service >/dev/null 2>&1 || true
    fi
fi

exit 0
