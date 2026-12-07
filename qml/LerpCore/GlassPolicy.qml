pragma Singleton
// Shell-wide glass policy and compositor material sync; read-only wrt Settings.
import QtQuick
import Quickshell.Hyprland
import LerpSystem

QtObject {
    id: root

    readonly property var defaults: Settings.defaultGlass() || {}
    readonly property var cfg: (Settings.glass && typeof Settings.glass === "object")
                               ? Settings.glass : defaults

    // Reading generation makes this binding follow every settings reload.
    readonly property string mode: {
        Settings.generation;
        return Settings.glassMode()
    }
    readonly property bool solid: mode === "none"
    readonly property bool blurOn: mode !== "none" && cfg.blurEnabled !== false

    function setting(key, fallback) {
        if (cfg[key] !== undefined)
            return cfg[key]
        return defaults[key] !== undefined ? defaults[key] : fallback
    }

    readonly property real opacity: setting("opacity")
    // Frost-mode menu fill; -1 follows the menu's own glass tint (the Tint slider) with a
    // 0.55 floor in dark mode, the pre-unification look the Tahoe preset selects.
    readonly property real frostMenuTint: setting("frostMenuTint", 0.58)
    function menuTint(follow, dark) {
        if (mode !== "frost")
            return follow
        return frostMenuTint >= 0 ? frostMenuTint : (dark ? Math.max(follow, 0.55) : follow)
    }
    // Per-shape compositor tint for Frost menus (lerp-blur-v1 set_material); -1 keeps the global Tint.
    function menuMaterialTint(follow, dark) {
        return mode === "frost" ? menuTint(follow, dark) : -1
    }
    readonly property real liquid: mode === "liquid" ? setting("liquid") : 0
    readonly property real rim: setting("rim")
    // Menu drop-shadow opacity multiplier (MenuGlassChrome): 1 = Lerp, Tahoe preset 1.2.
    readonly property real menuShadow: Math.max(0, Math.min(2, Number(setting("menuShadow", 1.0))))
    readonly property real grain: setting("grain")
    readonly property real blur: setting("blur")

    readonly property real glassBlurPx: Math.min(100, Math.max(0, 1.4 * blur))
    readonly property real glassBlurAmount: blurOn ? Math.min(1, glassBlurPx / 64) : 0

    property bool shaderReady: false
    property url shaderUrl: ""
    property bool gaming: false
    property bool nativeLiquidSupported: false
    property int _detectGen: 0
    readonly property var _probeCache: ({ blurMask: -1 })

    function resolveBlurMask() {
        if (!nativeLiquidSupported)
            return false
        if (_probeCache.blurMask < 0) {
            try {
                _probeCache.blurMask = String(HyprlandRequest.request(
                    Hyprland.requestSocketPath,
                    "lerp-liquid-stats")).indexOf("blur_mask=1") >= 0 ? 1 : 0
            } catch (e) {
                _probeCache.blurMask = 0
            }
        }
        return _probeCache.blurMask === 1
    }

    readonly property bool nativeLiquid: mode === "liquid" && nativeLiquidSupported && !gaming
    readonly property bool nativeMaterial: nativeLiquidSupported && blurOn
    // Fall back to solid panels when native compositor liquid is unavailable.
    readonly property bool panelSolid: solid || (mode === "liquid" && (!nativeLiquidSupported || gaming))
    readonly property bool enabled: !solid && shaderReady && !gaming
    readonly property bool liveWindows: !solid && mode === "liquid" && cfg.liveWindows !== false

    readonly property real paneFloor: 0.24
    readonly property color shapeColor: Qt.rgba(128 / 255, 128 / 255, 128 / 255, 61 / 255)
    readonly property string shapeColorHypr: "rgba(8080803d)"
    function paneColor(dark, tint) {
        if (nativeMaterial)
            return shapeColor
        if (dark)
            return Qt.rgba(0.10, 0.10, 0.11, Math.max(paneFloor, tint))
        return Qt.rgba(1, 1, 1, Math.max(paneFloor, tint * 0.55))
    }

    readonly property real windowBlur: setting("windowBlur", 40)
    readonly property real hyprBlurAmount: nativeLiquidSupported ? windowBlur : blur
    readonly property int hyprBlurPasses: hyprBlurAmount <= 0 ? 1 : (hyprBlurAmount < 20 ? 2 : 3)
    readonly property int hyprBlurSize: hyprBlurAmount <= 0 ? 1
        : Math.max(1, Math.round(hyprBlurAmount / (hyprBlurPasses === 2 ? 2.5 : 5)))

    function applyHyprBlur() {
        Hyprland.dispatch("function() hl.config({ decoration = { blur = { size = "
            + hyprBlurSize + ", passes = " + hyprBlurPasses + " } } }) end")
    }

    // Optical profile constants (bezel_width, dispersion, splay) are owned by hyprland.lua
    // so applyNativeLiquid never clobbers compositor config tuning.
    readonly property real nativeThickness: Math.min(64, 24 * 1.6 * liquid)
    readonly property real nativeSaturation: nativeLiquid ? 1.25 : 1.0
    readonly property real nativeTint: opacity

    readonly property string tintColor: typeof cfg.tintColor === "string" ? cfg.tintColor : "auto"
    // Graphite (#17171a) and white (#f7f7f9) track dark/light mode like "auto".
    readonly property bool neutralTint: /^#(17171a|f7f7f9)$/i.test(tintColor)
    readonly property string nativeTintColor: (/^#[0-9a-fA-F]{6}$/.test(tintColor) && !neutralTint)
        ? "rgba(" + tintColor.slice(1).toLowerCase() + "ff)"
        : (nativeDark ? "rgba(17171aff)" : "rgba(f7f7f9ff)")
    readonly property real nativeBlurPx: glassBlurPx
    readonly property real nativeGrain: 0.2 * grain
    readonly property bool nativeDark: Settings.bar.darkMode === true

    function detectNativeLiquid() {
        _probeCache.blurMask = -1
        try {
            nativeLiquidSupported = String(HyprlandRequest.request(
                Hyprland.requestSocketPath,
                "getoption decoration:lerp_liquid:enabled")).indexOf("bool:") >= 0
        } catch (e) {
            nativeLiquidSupported = false
        }
        _detectGen++
    }

    function applyNativeLiquid() {
        if (!nativeLiquidSupported)
            return
        Hyprland.dispatch("function() hl.config({ decoration = { lerp_liquid = {"
            + "enabled = " + (nativeMaterial ? "true" : "false")
            + ", strength = " + (nativeLiquid ? "1" : "0")
            + ", rim = " + Math.max(0, Math.min(2, rim))
            + ", thickness = " + nativeThickness
            + ", blur = " + nativeBlurPx
            + ", tint = " + nativeTint
            + ', tint_color = "' + nativeTintColor + '"'
            + ', shape_color = "' + shapeColorHypr + '"'
            + ", saturation = " + nativeSaturation
            + ", grain = " + nativeGrain
            + ", dark = " + (nativeDark ? "true" : "false")
            + " } } }) end")
    }
    onNativeLiquidChanged: root.applyNativeLiquid()
    onHyprBlurSizeChanged: root.applyHyprBlur()
    onHyprBlurPassesChanged: root.applyHyprBlur()
    onNativeMaterialChanged: root.applyNativeLiquid()
    onNativeBlurPxChanged: root.applyNativeLiquid()
    onLiquidChanged: root.applyNativeLiquid()
    onOpacityChanged: root.applyNativeLiquid()
    onNativeDarkChanged: root.applyNativeLiquid()
    onNativeTintColorChanged: root.applyNativeLiquid()
    onNativeSaturationChanged: root.applyNativeLiquid()
    onRimChanged: root.applyNativeLiquid()
    onGrainChanged: root.applyNativeLiquid()
    onBlurChanged: root.applyNativeLiquid()

    function syncCompositor() {
        root.detectNativeLiquid()
        root.applyHyprBlur()
        root.applyNativeLiquid()
    }

    property Connections settingsReload: Connections {
        target: Settings
        function onGenerationChanged() { root.applyNativeLiquid() }
    }

    Component.onCompleted: root.syncCompositor()

    property Connections hyprlandReload: Connections {
        target: Hyprland
        function onRawEvent(event) {
            if (event.name === "configreloaded")
                root.syncCompositor()
        }
    }
}
