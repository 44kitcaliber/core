pragma Singleton

import QtQuick
import Quickshell
import Quickshell.Hyprland
import LerpSystem

Scope {
    id: root

    readonly property var barCfg: Settings.bar || ({})
    readonly property int kbRepeatRate: barCfg.kbRepeatRate !== undefined ? Number(barCfg.kbRepeatRate) : 35
    readonly property int kbRepeatDelay: barCfg.kbRepeatDelay !== undefined ? Number(barCfg.kbRepeatDelay) : 250
    readonly property real mouseSens: barCfg.mouseSens !== undefined ? Number(barCfg.mouseSens) : 0
    readonly property bool mouseNatural: barCfg.mouseNatural === true
    readonly property bool tpNatural: barCfg.tpNatural !== false
    readonly property bool tpTap: barCfg.tpTap !== false
    readonly property bool tpDwt: barCfg.tpDwt !== false
    readonly property real tpScroll: barCfg.tpScroll !== undefined ? Number(barCfg.tpScroll) : 0.7
    readonly property bool centerNewWindows: barCfg.centerNewWindows !== false

    readonly property string inputSig: [kbRepeatRate, kbRepeatDelay, mouseSens, mouseNatural, tpNatural, tpTap, tpDwt, tpScroll].join("|")

    // general:floating_placement exists only in the hyprlerp fork.
    readonly property bool windowPlacementSupported: Quickshell.env("LERP_COMPOSITOR") === "hyprlerp"
    property string windowPlacementApplied: ""

    function applyInput() {
        function b(v) { return v ? "true" : "false"; }
        HyprlandRequest.request(Hyprland.requestSocketPath,
            "eval hl.config({ input = { repeat_rate = " + Math.round(kbRepeatRate)
            + ", repeat_delay = " + Math.round(kbRepeatDelay)
            + ", sensitivity = " + mouseSens.toFixed(2)
            + ", natural_scroll = " + b(mouseNatural)
            + ", touchpad = { natural_scroll = " + b(tpNatural)
            + ", tap_to_click = " + b(tpTap)
            + ", disable_while_typing = " + b(tpDwt)
            + ", scroll_factor = " + tpScroll.toFixed(2) + " } } })");
    }

    function applyWindowPlacement(center) {
        if (!windowPlacementSupported) return;
        var mode = (center === undefined ? centerNewWindows : center) ? "center" : "smart";
        if (mode === windowPlacementApplied) return;
        windowPlacementApplied = mode;
        HyprlandRequest.request(Hyprland.requestSocketPath,
            "eval hl.config({ general = { floating_placement = \"" + mode + "\" } })");
    }

    function syncAll() {
        if (!Settings.ready) return;
        inputApplyT.restart();
        applyWindowPlacement(centerNewWindows);
    }

    onInputSigChanged: if (Settings.ready) inputApplyT.restart()
    onCenterNewWindowsChanged: if (Settings.ready) applyWindowPlacement(centerNewWindows)

    Timer {
        id: inputApplyT
        interval: 150
        onTriggered: root.applyInput()
    }

    Connections {
        target: Settings
        function onReadyChanged() { root.syncAll(); }
    }

    Component.onCompleted: root.syncAll()
}
