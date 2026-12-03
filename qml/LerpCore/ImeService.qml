pragma Singleton
import QtQuick
import Quickshell
import Quickshell.Hyprland
import Quickshell.Io

Scope {
    id: s
    property bool enabled: true
    property bool available: false
    property bool toolMissing: false // stop probing after exit 127
    property string name: ""
    readonly property string shortLabel: {
        var n = String(name || "").toLowerCase();
        if (n === "" || n === "keyboard-us" || n === "keyboard") return "EN";
        if (n.indexOf("pinyin") >= 0) return "拼";
        if (n.indexOf("mozc") >= 0 || n.indexOf("japanese") >= 0) return "あ";
        if (n.indexOf("hangul") >= 0 || n.indexOf("korean") >= 0) return "한";
        if (n.indexOf("viet") >= 0) return "VI";
        return n.replace(/^keyboard-/, "").slice(0, 2).toUpperCase();
    }

    function refresh() { if (s.enabled && !s.toolMissing && !probe.running) probe.running = true; }
    function toggle() {
        if (!available) return;
        Quickshell.execDetached(["fcitx5-remote", "-t"]);
        refreshTimer.restart();
    }

    // One late startup probe catches fcitx5 when it finishes starting after the shell.
    Timer {
        id: lateBootProbe
        interval: 3000
        running: s.enabled && !s.available && !s.toolMissing
        onTriggered: s.refresh()
    }
    Timer { id: refreshTimer; interval: 250; onTriggered: s.refresh() }

    Connections {
        target: Hyprland
        ignoreUnknownSignals: true
        function onRawEvent(event) {
            if (!event || !s.enabled || s.toolMissing) return;
            var ev = String(event.name || "");
            if (ev === "configreloaded" || (s.available && (ev === "activewindow" || ev === "activewindowv2" || ev === "activelayout")))
                refreshTimer.restart();
        }
    }

    Component.onCompleted: s.refresh()

    Process {
        id: probe
        command: ["sh", "-c", "command -v fcitx5-remote >/dev/null 2>&1 || exit 127; fcitx5-remote -n 2>/dev/null"]
        onExited: (code, status) => {
            if (code === 127) { s.toolMissing = true; s.available = false; s.name = ""; }
        }
        stdout: StdioCollector {
            onStreamFinished: {
                if (s.toolMissing) return;
                var n = String(text || "").trim();
                s.available = n !== "";
                s.name = n;
            }
        }
    }
}
