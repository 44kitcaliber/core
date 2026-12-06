// Title-bar bridge: pushes the user's hidden and forced app-id lists and the
// traffic-light style into the window plugin. The plugin decides from the
// decoration protocol which windows get a compositor bar. The lists are also
// mirrored as comma-joined files under the config home, so startup helpers can
// load the plugin before the shell re-applies the same state.
// titlebars.style "wacos" also pushes WacOS's Tahoe bar metrics (and window
// corner radius); the compositor's own rounding is kept in a file and
// restored when the style goes back to "lerp".
import QtQuick
import Quickshell
import Quickshell.Hyprland
import Quickshell.Io
import LerpSystem

Scope {
    id: root

    readonly property var userHidden: Settings.titlebars ? (Settings.titlebars.hidden || []) : []
    readonly property var userForced: Settings.titlebars ? (Settings.titlebars.forced || []) : []
    readonly property int buttonStyle: Settings.appearance && Settings.appearance.trafficLights === "flat" ? 1 : 0
    readonly property string style: Settings.titlebars && Settings.titlebars.style === "wacos" ? "wacos" : "lerp"
    readonly property string titleAlign: Settings.titlebars && Settings.titlebars.titleAlign ? String(Settings.titlebars.titleAlign) : "auto"
    readonly property string titleHinting: Settings.titlebars && Settings.titlebars.titleHinting ? String(Settings.titlebars.titleHinting) : "auto"
    readonly property string roundingPath: Paths.config("lerp/titlebars-rounding")
    // Lerp's values match bin/hyprdecor-apply. WacOS's come from its Tahoe theme
    // (janelas/mj1.rs, mj5.rs): 32 px bar, lights 14 px on a 23 px pitch centred
    // 16 px in, 13 px semibold title in [80, w - 80], window radius 16.
    readonly property var presets: ({
        lerp: { height: 28, font_family: "Inter", font_size: 10, font_weight: 600, button_size: 12, button_gap: 8, button_inset: 8,
                title_margin: 0, title_align: 0, title_hinting: -1, rounding: 0 },
        wacos: { height: 32, font_family: "Inter", font_size: 13, font_weight: 600, button_size: 14, button_gap: 9, button_inset: 9,
                 title_margin: 80, title_align: 0, title_hinting: 0, rounding: 16 }
    })
    readonly property string hiddenPath: Paths.config("lerp/titlebars-hidden")
    readonly property string forcedPath: Paths.config("lerp/titlebars-forced")

    // Signature of the last push that fully succeeded. A failed push enables
    // the retry timer until all three socket calls succeed.
    property string appliedSig: ""
    property bool retryNeeded: false

    // Declared before the value handlers: an early Settings change can call
    // applySoon() while the object is still being built.
    Timer { id: coalescer; interval: 80; onTriggered: root.apply() }
    Timer { id: retryTimer; interval: 5000; repeat: true; running: root.retryNeeded; onTriggered: root.apply() }

    FileView { id: hiddenMirror; path: root.hiddenPath; printErrors: false; watchChanges: false }
    FileView { id: forcedMirror; path: root.forcedPath; printErrors: false; watchChanges: false }
    FileView { id: roundingStore; path: root.roundingPath; printErrors: false; watchChanges: false; blockLoading: true }

    onUserHiddenChanged: root.applySoon()
    onUserForcedChanged: root.applySoon()
    onButtonStyleChanged: root.applySoon()
    onStyleChanged: root.applySoon()
    onTitleAlignChanged: root.applySoon()
    onTitleHintingChanged: root.applySoon()

    Connections {
        target: Settings
        function onGenerationChanged() { root.applySoon() }
    }

    Component.onCompleted: root.applySoon()

    function buttonsStyle() {
        return root.buttonStyle
    }

    function applySoon() {
        if (coalescer) coalescer.restart()
    }

    function apply() {
        if (!hiddenMirror || !forcedMirror) return

        var hidden = root.userHidden.join(",")
        var forced = root.userForced.join(",")
        var style = root.buttonsStyle()
        var bar = root.barValues()
        var sig = hidden + "\n" + forced + "\n" + style + "\n" + JSON.stringify(bar)
        if (sig === root.appliedSig) {
            root.retryNeeded = false
            return
        }

        hiddenMirror.setText(hidden)
        forcedMirror.setText(forced)

        var requests = [
            'eval hl.plugin.hyprdecor.hidden_for("' + luaEscape(hidden) + '")',
            'eval hl.plugin.hyprdecor.forced_for("' + luaEscape(forced) + '")',
            "eval hl.config({ plugin = { hyprdecor = { buttons_style = " + style + " } } })"
        ]
        for (var i = 0; i < requests.length; i++) {
            if (HyprlandRequest.request(Hyprland.requestSocketPath, requests[i]) !== "ok") {
                root.retryNeeded = true
                return
            }
        }
        if (bar && !root.applyBar(bar)) {
            root.retryNeeded = true
            return
        }
        root.appliedSig = sig
        root.retryNeeded = false
    }

    // Values to push, or null when the plugin keeps what bin/hyprdecor-apply set:
    // "lerp" with no WacOS override in place and no title overrides.
    function barValues() {
        var p = root.presets[root.style]
        var overridden = root.titleAlign !== "auto" || root.titleHinting !== "auto"
        if (root.style === "lerp" && !overridden && root.savedRounding() < 0)
            return null
        var v = {}
        for (var k in p) v[k] = p[k]
        if (root.titleAlign !== "auto") v.title_align = root.titleAlign === "left" ? 1 : 0
        var hints = { compositor: -1, none: 0, slight: 1, full: 3 }
        if (hints[root.titleHinting] !== undefined) v.title_hinting = hints[root.titleHinting]
        return v
    }

    function savedRounding() {
        var t = String(roundingStore.text() || "").trim()
        return /^\d+$/.test(t) ? Number(t) : -1
    }

    function currentRounding() {
        var r = String(HyprlandRequest.request(Hyprland.requestSocketPath, "getoption decoration:rounding"))
        var m = /int:\s*(-?\d+)/.exec(r)
        return m ? Number(m[1]) : -1
    }

    function applyBar(v) {
        var known = ["height", "font_size", "font_weight", "button_size", "button_gap", "button_inset"]
        var parts = ['font_family = "' + luaEscape(v.font_family) + '"']
        for (var i = 0; i < known.length; i++) parts.push(known[i] + " = " + v[known[i]])
        if (HyprlandRequest.request(Hyprland.requestSocketPath,
                "eval hl.config({ plugin = { hyprdecor = { " + parts.join(", ") + " } } })") !== "ok")
            return false
        // Title options need a newer hyprdecor; an older plugin keeps its centred title.
        HyprlandRequest.request(Hyprland.requestSocketPath, "eval hl.config({ plugin = { hyprdecor = { title_margin = "
            + v.title_margin + ", title_align = " + v.title_align + ", title_hinting = " + v.title_hinting + " } } })")

        var saved = root.savedRounding()
        var radius = v.rounding
        if (radius > 0 && saved < 0) {
            var now = root.currentRounding()
            if (now >= 0) roundingStore.setText(String(now))
        } else if (radius === 0 && saved >= 0) {
            radius = saved
            roundingStore.setText("")
        }
        if (radius > 0)
            return HyprlandRequest.request(Hyprland.requestSocketPath,
                "eval hl.config({ decoration = { rounding = " + radius + " } })") === "ok"
        return true
    }

    // The lists sit inside a Lua string literal, so backslashes, quotes and
    // line breaks in an app id must be escaped for the compositor's parser.
    function luaEscape(text) {
        return String(text)
            .replace(/\\/g, "\\\\")
            .replace(/"/g, '\\"')
            .replace(/\n/g, "\\n")
            .replace(/\r/g, "\\r")
    }
}
