// Title-bar bridge: pushes the user's hidden and forced app-id lists and the
// traffic-light style into the window plugin. The plugin decides from the
// decoration protocol which windows get a compositor bar. The lists are also
// mirrored as comma-joined files under the config home, so startup helpers can
// load the plugin before the shell re-applies the same state.
import QtQuick
import Quickshell
import Quickshell.Hyprland
import Quickshell.Io
import LerpSystem

Scope {
    id: root

    readonly property var userHidden: Settings.titlebars ? (Settings.titlebars.hidden || []) : []
    readonly property var userForced: Settings.titlebars ? (Settings.titlebars.forced || []) : []
    readonly property string hiddenPath: Paths.config("lerp/titlebars-hidden")
    readonly property string forcedPath: Paths.config("lerp/titlebars-forced")

    // Signature of the last push that fully succeeded. A failed push leaves it
    // stale, so the retry timer resends everything.
    property string appliedSig: ""

    // Declared before the value handlers: an early Settings change can call
    // applySoon() while the object is still being built.
    Timer { id: coalescer; interval: 80; onTriggered: root.apply() }
    Timer { id: retryTimer; interval: 5000; repeat: true; running: true; onTriggered: root.apply() }

    FileView { id: hiddenMirror; path: root.hiddenPath; printErrors: false; watchChanges: false }
    FileView { id: forcedMirror; path: root.forcedPath; printErrors: false; watchChanges: false }

    onUserHiddenChanged: root.applySoon()
    onUserForcedChanged: root.applySoon()

    Connections {
        target: Settings
        function onGenerationChanged() { root.applySoon() }
    }

    Component.onCompleted: root.applySoon()

    function buttonsStyle() {
        var appearance = Settings.appearance
        return appearance && appearance.trafficLights === "flat" ? 1 : 0
    }

    function applySoon() {
        if (coalescer) coalescer.restart()
    }

    function apply() {
        if (!hiddenMirror || !forcedMirror) return

        var hidden = root.userHidden.join(",")
        var forced = root.userForced.join(",")
        var style = root.buttonsStyle()
        var sig = hidden + "\n" + forced + "\n" + style
        if (sig === root.appliedSig) return

        hiddenMirror.setText(hidden)
        forcedMirror.setText(forced)

        var requests = [
            'eval hl.plugin.hyprdecor.hidden_for("' + luaEscape(hidden) + '")',
            'eval hl.plugin.hyprdecor.forced_for("' + luaEscape(forced) + '")',
            "eval hl.config({ plugin = { hyprdecor = { buttons_style = " + style + " } } })"
        ]
        for (var i = 0; i < requests.length; i++) {
            if (HyprlandRequest.request(Hyprland.requestSocketPath, requests[i]) !== "ok") return
        }
        root.appliedSig = sig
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
