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
    readonly property bool tpClickfinger: barCfg.tpClickfinger !== false
    readonly property bool tpTapAndDrag: barCfg.tpTapAndDrag !== false
    readonly property int tpDragLock: barCfg.tpDragLock !== undefined ? Math.max(0, Math.min(2, Math.round(Number(barCfg.tpDragLock)))) : 0
    readonly property bool tpThreeFingerDrag: barCfg.tpThreeFingerDrag === true
    readonly property bool tpDisableOnMouse: barCfg.tpDisableOnMouse === true
    readonly property int tpSwipeDistance: barCfg.tpSwipeDistance !== undefined ? Math.max(250, Math.min(1100, Math.round(Number(barCfg.tpSwipeDistance)))) : 700
    readonly property bool tpSwipeInvert: barCfg.tpSwipeInvert === true
    readonly property string tpThreeFingerTap: barCfg.tpThreeFingerTap ? String(barCfg.tpThreeFingerTap) : "middle"
    readonly property bool tpGestureSpaces: barCfg.tpGestureSpaces !== false
    readonly property bool tpGestureMissionControl: barCfg.tpGestureMissionControl !== false
    readonly property bool tpGestureAppExpose: barCfg.tpGestureAppExpose !== false
    readonly property bool tpGestureSwitcher: barCfg.tpGestureSwitcher !== false
    readonly property bool tpGestureVolume: barCfg.tpGestureVolume !== false
    readonly property bool tpGestureAppsGrid: barCfg.tpGestureAppsGrid !== false
    readonly property bool tpGestureShowDesktop: barCfg.tpGestureShowDesktop !== false
    readonly property bool tpGestureNotifications: barCfg.tpGestureNotifications !== false
    readonly property bool centerNewWindows: barCfg.centerNewWindows !== false

    // Settings → Appearance → Window shadows. Defaults mirror Lerp's 50-look-and-feel.lua,
    // so nothing is pushed at startup until the user moves away from them.
    readonly property var appearanceCfg: Settings.appearance || ({})
    readonly property bool shadowsOn: appearanceCfg.windowShadows !== false
    readonly property int shadowSize: appearanceCfg.shadowSize !== undefined ? Math.max(0, Math.min(60, Math.round(Number(appearanceCfg.shadowSize)))) : 18
    readonly property bool shadowSoft: appearanceCfg.shadowSoft === true
    readonly property int shadowInactiveSize: appearanceCfg.shadowInactiveSize !== undefined ? Math.max(-1, Math.min(60, Math.round(Number(appearanceCfg.shadowInactiveSize)))) : -1
    readonly property bool windowRim: appearanceCfg.windowRim === true
    // Tahoe 1 px black outline outside the frame (opaque dark, ~0.2 light); off = Lerp's faint white border.
    readonly property bool windowOutline: appearanceCfg.windowOutline === true
    // "lerp" = 50-look-and-feel.lua, "tahoe" = measured macOS Tahoe 26.7.3 window shadows
    // (desktop/docs/research/tahoe-ui-pipeline.md §5), "custom" = the size/soft/inactive controls.
    readonly property string shadowPreset: ["lerp", "tahoe", "custom"].indexOf(appearanceCfg.shadowPreset) >= 0 ? appearanceCfg.shadowPreset : "lerp"
    readonly property bool darkMode: barCfg.darkMode !== false
    readonly property bool shadowDefaults: shadowsOn && shadowPreset === "lerp" && !windowRim && !windowOutline
    readonly property string shadowSig: [shadowsOn, shadowPreset, shadowSize, shadowSoft, shadowInactiveSize, windowRim, windowOutline, (shadowPreset === "tahoe" || windowOutline) ? darkMode : ""].join("|")

    // Complete shadow spec for the current preset, so switching presets never leaves values behind.
    function shadowSpec() {
        var lerp = { gaussian: false, range: 18, power: 2, offset: [0, 4], color: "00000038",
                     rangeInactive: 18, offsetInactive: [0, 4], colorInactive: "00000038", rim: windowRim, rimColor: "ffffff42", rimColorInactive: "ffffff24" };
        if (shadowPreset === "tahoe") {
            // Gaussian fit: active σ 19.4, dy 18, α 0.39 light / 0.69 dark; inactive σ 11.5, dy 8,
            // α 0.24 / 0.43. hyprlerp's gaussian uses σ = range / 3. 1 px rim on all edges (+42 in dark).
            return { gaussian: true, range: 58, power: 2, offset: [0, 18], color: darkMode ? "000000b0" : "00000063",
                     rangeInactive: 35, offsetInactive: [0, 8], colorInactive: darkMode ? "0000006e" : "0000003d",
                     rim: windowRim, rimColor: "ffffff42", rimColorInactive: "ffffff24" };
        }
        if (shadowPreset === "custom") {
            var inactive = shadowInactiveSize >= 0 ? shadowInactiveSize : shadowSize;
            lerp.gaussian = shadowSoft;
            lerp.range = shadowSize;
            lerp.rangeInactive = inactive;
        }
        return lerp;
    }
    property bool shadowTouched: false

    readonly property string inputSig: [
        kbRepeatRate, kbRepeatDelay, mouseSens, mouseNatural,
        tpNatural, tpTap, tpDwt, tpScroll, tpClickfinger, tpTapAndDrag, tpDragLock,
        tpThreeFingerDrag, tpDisableOnMouse, tpSwipeDistance, tpSwipeInvert, tpThreeFingerTap,
        tpGestureSpaces, tpGestureMissionControl, tpGestureAppExpose, tpGestureSwitcher,
        tpGestureVolume, tpGestureAppsGrid, tpGestureShowDesktop, tpGestureNotifications
    ].join("|")

    // Settings → Desktop & Dock / Menu Bar → "Over full-screen apps". hyprlerp's
    // layers:fullscreen_edge_reveal_{bottom,top}: 0 off, 1 rest at the edge, 2 hit the edge twice.
    readonly property var dockCfg: Settings.dock || ({})
    readonly property int dockFullscreenReveal: dockCfg.fullscreenReveal === "off" ? 0 : dockCfg.fullscreenReveal === "doubleBump" ? 2 : 1
    readonly property int barFullscreenReveal: barCfg.fullscreenReveal === "off" ? 0 : barCfg.fullscreenReveal === "doubleBump" ? 2 : 1
    readonly property string revealSig: dockFullscreenReveal + "|" + barFullscreenReveal

    function applyFullscreenReveal() {
        // the options exist only in hyprlerp, hence pcall
        HyprlandRequest.request(Hyprland.requestSocketPath,
            "eval pcall(hl.config, { layers = { fullscreen_edge_reveal_bottom = " + dockFullscreenReveal
            + ", fullscreen_edge_reveal_top = " + barFullscreenReveal + " } })");
    }

    // general:floating_placement exists only in the hyprlerp fork.
    readonly property bool windowPlacementSupported: Quickshell.env("LERP_COMPOSITOR") === "hyprlerp"
    property string windowPlacementApplied: ""

    function applyInput() {
        function b(v) { return v ? "true" : "false"; }
        var tp = "natural_scroll = " + b(tpNatural)
            + ", tap_to_click = " + b(tpTap)
            + ", tap_and_drag = " + b(tpTapAndDrag)
            + ", drag_lock = " + tpDragLock
            + ", drag_3fg = " + (tpThreeFingerDrag ? 1 : 0)
            + ", clickfinger_behavior = " + b(tpClickfinger)
            + ", disable_while_typing = " + b(tpDwt)
            + ", scroll_factor = " + tpScroll.toFixed(2);
        var forkOpt = "pcall(hl.config, { input = { touchpad = { disable_on_external_mouse = " + b(tpDisableOnMouse) + " } } }); ";

        var tapMode = (tpThreeFingerTap === "spotlight" || tpThreeFingerTap === "off") ? tpThreeFingerTap : "middle";
        var gesturesCall = "if _G.lerp_apply_gestures then _G.lerp_apply_gestures({"
            + " three_finger_drag = " + b(tpThreeFingerDrag)
            + ", three_finger_tap = \"" + tapMode + "\""
            + ", spaces = " + b(tpGestureSpaces)
            + ", mission_control = " + b(tpGestureMissionControl)
            + ", app_expose = " + b(tpGestureAppExpose)
            + ", switcher = " + b(tpGestureSwitcher)
            + ", volume = " + b(tpGestureVolume)
            + ", apps_grid = " + b(tpGestureAppsGrid)
            + ", show_desktop = " + b(tpGestureShowDesktop)
            + ", notifications = " + b(tpGestureNotifications)
            + " }) end";

        HyprlandRequest.request(Hyprland.requestSocketPath,
            "eval hl.config({ input = { repeat_rate = " + Math.round(kbRepeatRate)
            + ", repeat_delay = " + Math.round(kbRepeatDelay)
            + ", sensitivity = " + mouseSens.toFixed(2)
            + ", natural_scroll = " + b(mouseNatural)
            + ", touchpad = { " + tp + " } }"
            + ", gestures = { workspace_swipe_distance = " + tpSwipeDistance
            + ", workspace_swipe_invert = " + b(tpSwipeInvert) + " } }); "
            + forkOpt + gesturesCall);
    }

    function applyWindowPlacement(center) {
        if (!windowPlacementSupported) return;
        var mode = (center === undefined ? centerNewWindows : center) ? "center" : "smart";
        if (mode === windowPlacementApplied) return;
        windowPlacementApplied = mode;
        HyprlandRequest.request(Hyprland.requestSocketPath,
            "eval hl.config({ general = { floating_placement = \"" + mode + "\" } })");
    }

    function applyShadows() {
        function b(v) { return v ? "true" : "false"; }
        function v2(v) { return "{ " + v[0] + ", " + v[1] + " }"; }
        var s = shadowSpec();
        var outline = windowOutline ? (darkMode ? ["000000e3", "000000cc"] : ["00000033", "0000002b"]) : ["ffffff2a", "ffffff1c"];
        // gaussian/*_inactive/rim exist only in hyprlerp, hence pcall.
        HyprlandRequest.request(Hyprland.requestSocketPath,
            "eval hl.config({ decoration = { shadow = { enabled = " + b(shadowsOn) + ", range = " + s.range
            + ", render_power = " + s.power + ", offset = " + v2(s.offset)
            + ", color = \"rgba(" + s.color + ")\", color_inactive = \"rgba(" + s.colorInactive + ")\" } } }); "
            + "pcall(hl.config, { decoration = { shadow = { gaussian = " + b(s.gaussian)
            + ", range_inactive = " + s.rangeInactive + ", offset_inactive = " + v2(s.offsetInactive)
            + " }, rim = { enabled = " + b(s.rim) + ", color = \"rgba(" + s.rimColor + ")\", color_inactive = \"rgba(" + s.rimColorInactive + ")\" } } }); "
            + "hl.config({ general = { border_size = 1, [\"col.active_border\"] = \"rgba(" + outline[0] + ")\", [\"col.inactive_border\"] = \"rgba(" + outline[1] + ")\" } })");
    }

    function syncAll() {
        if (!Settings.ready) return;
        inputApplyT.restart();
        if (!shadowDefaults || shadowTouched) shadowApplyT.restart();
        applyWindowPlacement(centerNewWindows);
        applyFullscreenReveal();
    }

    onInputSigChanged: if (Settings.ready) inputApplyT.restart()
    onShadowSigChanged: if (Settings.ready) { shadowTouched = true; shadowApplyT.restart(); }
    onCenterNewWindowsChanged: if (Settings.ready) applyWindowPlacement(centerNewWindows)
    onRevealSigChanged: if (Settings.ready) applyFullscreenReveal()

    Timer {
        id: inputApplyT
        interval: 150
        onTriggered: root.applyInput()
    }

    Timer {
        id: shadowApplyT
        interval: 150
        onTriggered: root.applyShadows()
    }

    Connections {
        target: Settings
        function onReadyChanged() { root.syncAll(); }
    }

    Component.onCompleted: root.syncAll()
}
