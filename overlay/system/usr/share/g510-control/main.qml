import QtQuick 2.12
import Lomiri.Components 1.3

MainView {
    id: root
    applicationName: "g510-control"
    width: units.gu(45)
    height: units.gu(80)
    backgroundColor: "#111318"

    property var st: ({
        preset: "balanced",
        gpu_max_khz: 800000,
        gpu_cur_khz: 0,
        cpu_big_max_khz: 2301000,
        cpu_little_max_khz: 1801000,
        cpu_big_cur_khz: 0,
        cpu_little_cur_khz: 0,
        cpu_turbo_big_khz: 0,
        cpu_turbo_little_khz: 0,
        governor: "schedutil",
        eem_offset: -4,
        charge_limit: 85,
        battery_pct: 0,
        battery_status: "-",
        charging_blocked: 0,
        temp_cpu_c: 0,
        temp_bat_c: 0,
        zram_used_mb: 0,
        zram_total_mb: 0
    })

    function fetchStatus() {
        var xhr = new XMLHttpRequest();
        xhr.open("GET", "http://127.0.0.1:18510/status", true);
        xhr.onreadystatechange = function() {
            if (xhr.readyState === XMLHttpRequest.DONE && xhr.status === 200) {
                try { st = JSON.parse(xhr.responseText); } catch (e) {}
            }
        };
        xhr.send();
    }

    function applyPayload(obj) {
        var xhr = new XMLHttpRequest();
        xhr.open("POST", "http://127.0.0.1:18510/apply", true);
        xhr.setRequestHeader("Content-Type", "application/json");
        xhr.onreadystatechange = function() {
            if (xhr.readyState === XMLHttpRequest.DONE && xhr.status === 200) {
                try { st = JSON.parse(xhr.responseText); } catch (e) {}
            }
        };
        xhr.send(JSON.stringify(obj));
    }

    Timer {
        interval: 1500
        running: true
        repeat: true
        triggeredOnStart: true
        onTriggered: fetchStatus()
    }

    Page {
        id: mainPage
        header: PageHeader {
            title: "G510 Control Center"
            StyleHints {
                foregroundColor: "#FFFFFF"
                backgroundColor: "#1A1D24"
                dividerColor: "#2A2E39"
            }
        }

        Flickable {
            anchors.top: mainPage.header.bottom
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.bottom: parent.bottom
            contentHeight: col.height + units.gu(4)
            clip: true

            Column {
                id: col
                anchors.top: parent.top
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.margins: units.gu(2)
                spacing: units.gu(2)

                // Telemetry Summary Card
                Rectangle {
                    width: parent.width
                    height: teleGrid.height + units.gu(3)
                    radius: units.gu(1.5)
                    color: "#1B1F28"
                    border.color: "#2C3240"

                    Grid {
                        id: teleGrid
                        anchors.centerIn: parent
                        width: parent.width - units.gu(3)
                        columns: 2
                        rowSpacing: units.gu(1.2)
                        columnSpacing: units.gu(1.5)

                        Column {
                            width: (parent.width - units.gu(1.5)) / 2
                            Label { text: "GPU (GE8320)"; color: "#8E96A6"; fontSize: "small" }
                            Label {
                                text: Math.round(st.gpu_cur_khz / 1000) + " / " + Math.round(st.gpu_max_khz / 1000) + " MHz"
                                color: "#FF7043"; fontSize: "medium"; font.bold: true
                            }
                        }
                        Column {
                            width: (parent.width - units.gu(1.5)) / 2
                            Label { text: "CPU (Big / Little)"; color: "#8E96A6"; fontSize: "small" }
                            Label {
                                text: Math.round(st.cpu_big_cur_khz / 1000) + " / " + Math.round(st.cpu_little_cur_khz / 1000) + " MHz"
                                color: "#4FC3F7"; fontSize: "medium"; font.bold: true
                            }
                        }
                        Column {
                            width: (parent.width - units.gu(1.5)) / 2
                            Label { text: "Pil & Akıllı Şarj"; color: "#8E96A6"; fontSize: "small" }
                            Label {
                                text: st.battery_pct + "% (" + (st.charging_blocked ? "Limitli" : st.battery_status) + ")"
                                color: "#81C784"; fontSize: "medium"; font.bold: true
                            }
                        }
                        Column {
                            width: (parent.width - units.gu(1.5)) / 2
                            Label { text: "Sıcaklık / zRAM"; color: "#8E96A6"; fontSize: "small" }
                            Label {
                                text: st.temp_cpu_c + "°C  |  " + st.zram_used_mb + "/" + st.zram_total_mb + " MB"
                                color: "#FFD54F"; fontSize: "medium"; font.bold: true
                            }
                        }
                    }
                }

                // Presets
                Label { text: "Performans Profilleri"; color: "#D0D6E2"; font.bold: true }
                Grid {
                    width: parent.width
                    columns: 2
                    rowSpacing: units.gu(1)
                    columnSpacing: units.gu(1)

                    Repeater {
                        model: [
                            { id: "battery", label: "Pil Tasarrufu\n400 MHz GPU | UV" },
                            { id: "balanced", label: "Dengeli UV\n680 MHz | -25 mV" },
                            { id: "performance", label: "Performans\n800 MHz | 2.45 GHz" },
                            { id: "extreme", label: "Extreme OC\n850 MHz | 2.50 GHz" }
                        ]
                        Button {
                            width: (parent.width - units.gu(1)) / 2
                            height: units.gu(6.5)
                            text: modelData.label
                            color: st.preset === modelData.id ? "#E95420" : "#252A36"
                            onClicked: applyPayload({ preset: modelData.id })
                        }
                    }
                }

                // GPU Max Freq
                Label { text: "GPU Tavan Frekansı: " + Math.round(st.gpu_max_khz / 1000) + " MHz"; color: "#D0D6E2"; font.bold: true }
                Row {
                    width: parent.width
                    spacing: units.gu(0.8)
                    Repeater {
                        model: [400000, 500000, 680000, 800000, 850000]
                        Button {
                            width: (parent.width - units.gu(3.2)) / 5
                            text: Math.round(modelData / 1000)
                            color: st.gpu_max_khz === modelData ? "#FF7043" : "#252A36"
                            onClicked: applyPayload({ gpu_max_khz: modelData })
                        }
                    }
                }

                // CPU Turbo OC
                Label {
                    text: "CPU Turbo OC: " + (st.cpu_turbo_big_khz > 0 ? (st.cpu_turbo_big_khz / 1000000).toFixed(2) + " / " + (st.cpu_turbo_little_khz / 1000000).toFixed(2) + " GHz" : "Stok (2.30 / 1.80 GHz)")
                    color: "#D0D6E2"; font.bold: true
                }
                Row {
                    width: parent.width
                    spacing: units.gu(0.8)
                    Repeater {
                        model: [
                            { label: "Stok", big: 0, lit: 0 },
                            { label: "2.45 GHz", big: 2450000, lit: 1950000 },
                            { label: "2.50 GHz", big: 2500000, lit: 2000000 }
                        ]
                        Button {
                            width: (parent.width - units.gu(1.6)) / 3
                            text: modelData.label
                            color: st.cpu_turbo_big_khz === modelData.big ? "#4FC3F7" : "#252A36"
                            onClicked: applyPayload({ cpu_turbo_big_khz: modelData.big, cpu_turbo_little_khz: modelData.lit })
                        }
                    }
                }

                // CPU Governor
                Label { text: "CPU Governor: " + st.governor; color: "#D0D6E2"; font.bold: true }
                Row {
                    width: parent.width
                    spacing: units.gu(0.8)
                    Repeater {
                        model: ["schedutil", "performance", "powersave"]
                        Button {
                            width: (parent.width - units.gu(1.6)) / 3
                            text: modelData
                            color: st.governor === modelData ? "#7E57C2" : "#252A36"
                            onClicked: applyPayload({ governor: modelData })
                        }
                    }
                }

                // EEM Undervolt
                Label { text: "EEM Undervolt: " + (st.eem_offset * 6.25).toFixed(2) + " mV"; color: "#D0D6E2"; font.bold: true }
                Row {
                    width: parent.width
                    spacing: units.gu(0.8)
                    Repeater {
                        model: [0, -2, -4, -5, -6]
                        Button {
                            width: (parent.width - units.gu(3.2)) / 5
                            text: modelData === 0 ? "0" : (modelData * 6.25).toFixed(0)
                            color: st.eem_offset === modelData ? "#26A69A" : "#252A36"
                            onClicked: applyPayload({ eem_offset: modelData })
                        }
                    }
                }

                // Smart Charge Limit
                Label { text: "Akıllı Şarj Limiti (MT6370): %" + st.charge_limit; color: "#D0D6E2"; font.bold: true }
                Row {
                    width: parent.width
                    spacing: units.gu(0.8)
                    Repeater {
                        model: [80, 85, 90, 100]
                        Button {
                            width: (parent.width - units.gu(2.4)) / 4
                            text: modelData === 100 ? "Kapalı" : "%" + modelData
                            color: st.charge_limit === modelData ? "#81C784" : "#252A36"
                            onClicked: applyPayload({ charge_limit: modelData })
                        }
                    }
                }
            }
        }
    }
}
