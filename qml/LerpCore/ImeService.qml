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
    property string pendingTarget: ""
    property var items: []
    property bool showName: false

    function badgeFor(raw) {
        var n = String(raw || "").toLowerCase();
        if (n === "" || n === "keyboard" || n === "keyboard-us" || n.indexOf("keyboard-us-") === 0) return "A";
        if (n === "keyboard-latam" || n === "keyboard-es" || n.indexOf("keyboard-es-") === 0 || n.indexOf("keyboard-latam-") === 0) return "ES";
        if (n.indexOf("pinyin") >= 0) return "拼";
        if (n.indexOf("mozc") >= 0 || n.indexOf("anthy") >= 0 || n.indexOf("japanese") >= 0 || n === "keyboard-jp") return "あ";
        if (n.indexOf("hangul") >= 0 || n.indexOf("korean") >= 0 || n === "keyboard-kr") return "한";
        if (n.indexOf("viet") >= 0 || n.indexOf("unikey") >= 0) return "VI";
        if (n === "keyboard-fr" || n.indexOf("keyboard-fr-") === 0) return "FR";
        if (n === "keyboard-de" || n.indexOf("keyboard-de-") === 0) return "DE";
        if (n === "keyboard-br" || n.indexOf("keyboard-br-") === 0 || n === "keyboard-pt" || n.indexOf("keyboard-pt-") === 0) return "PT";
        if (n === "keyboard-ru" || n.indexOf("keyboard-ru-") === 0) return "RU";
        return n.replace(/^keyboard-/, "").slice(0, 2).toUpperCase();
    }

    function displayNameFor(raw) {
        var n = String(raw || "").trim();
        var lo = n.toLowerCase();
        if (lo === "keyboard-us") return "ABC";
        if (lo === "keyboard-us-altgr-intl") return "US International";
        if (lo === "keyboard-us-intl") return "US International";
        if (lo === "keyboard-latam") return "Spanish (Latin America)";
        if (lo === "keyboard-es") return "Spanish";
        if (lo === "mozc") return "Japanese (Mozc)";
        if (lo === "anthy") return "Japanese (Anthy)";
        if (lo === "pinyin") return "Pinyin";
        if (lo === "hangul") return "Korean";
        if (lo.indexOf("keyboard-") === 0) {
            var rest = n.slice(9).replace(/-/g, " ");
            return rest.charAt(0).toUpperCase() + rest.slice(1);
        }
        return n !== "" ? (n.charAt(0).toUpperCase() + n.slice(1)) : "ABC";
    }

    readonly property string shortLabel: badgeFor(name)
    readonly property string currentDisplayName: displayNameFor(name)

    function refresh() {
        if (!s.enabled || s.toolMissing) return;
        if (!probe.running) probe.running = true;
        if (!listProbe.running) listProbe.running = true;
    }

    function toggle() {
        if (!available) return;
        Quickshell.execDetached(["fcitx5-remote", "-t"]);
        refreshTimer.restart();
    }

    function setCurrent(id) {
        var target = String(id || "").trim();
        if (!available || target === "") return;
        s.name = target;
        s.pendingTarget = target;
        Quickshell.execDetached(["fcitx5-remote", "-s", target]);
        // Re-apply once after layer-shell popover focus returns to the active client.
        applyTimer.restart();
        refreshTimer.restart();
    }

    function toggleShowName() {
        s.showName = !s.showName;
    }

    // One late startup probe catches fcitx5 when it finishes starting after the shell.
    Timer {
        id: lateBootProbe
        interval: 3000
        running: s.enabled && !s.available && !s.toolMissing
        onTriggered: s.refresh()
    }
    Timer {
        id: applyTimer
        interval: 90
        onTriggered: {
            if (s.pendingTarget !== "") {
                Quickshell.execDetached(["fcitx5-remote", "-s", s.pendingTarget]);
                s.pendingTarget = "";
                refreshTimer.restart();
            }
        }
    }
    Timer { id: refreshTimer; interval: 280; onTriggered: s.refresh() }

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
            if (code === 127) {
                s.toolMissing = true;
                s.available = false;
                s.name = "";
                s.items = [];
            } else if (code === 0) {
                // Keep indicator visible while fcitx5 is alive even if no text-input-v3
                // client currently holds focus (fcitx5-remote -n transiently outputs "").
                s.available = true;
            } else if (s.items.length === 0) {
                s.available = false;
            }
        }
        stdout: StdioCollector {
            onStreamFinished: {
                if (s.toolMissing) return;
                var n = String(text || "").trim();
                if (n !== "") {
                    s.available = true;
                    s.name = n;
                } else if (s.name === "" && s.items.length > 0) {
                    s.name = s.items[0].id;
                }
                if (s.available && s.items.length === 0 && !listProbe.running)
                    listProbe.running = true;
            }
        }
    }

    Process {
        id: listProbe
        command: ["sh", "-c",
            "grp=$(busctl --user call org.fcitx.Fcitx5 /controller org.fcitx.Fcitx.Controller1 CurrentInputMethodGroup 2>/dev/null | sed -n 's/^s \"\\(.*\\)\"$/\\1/p'); " +
            "[ -n \"$grp\" ] || grp=Default; " +
            "busctl --user --json=short call org.fcitx.Fcitx5 /controller org.fcitx.Fcitx.Controller1 InputMethodGroupInfo s \"$grp\" 2>/dev/null"
        ]
        stdout: StdioCollector {
            onStreamFinished: {
                if (s.toolMissing) return;
                var raw = String(text || "").trim();
                var parsed = [];
                if (raw !== "") {
                    try {
                        var obj = JSON.parse(raw);
                        var arr = obj && obj.data && obj.data.length >= 2 ? obj.data[1] : [];
                        for (var i = 0; i < arr.length; i++) {
                            var entry = arr[i];
                            var id = Array.isArray(entry) && entry.length > 0 ? String(entry[0] || "").trim() : "";
                            if (id !== "")
                                parsed.push({ id: id, badge: s.badgeFor(id), label: s.displayNameFor(id) });
                        }
                    } catch (e) {}
                }
                if (parsed.length === 0 && s.name !== "")
                    parsed.push({ id: s.name, badge: s.badgeFor(s.name), label: s.displayNameFor(s.name) });
                if (parsed.length > 0) {
                    s.items = parsed;
                    s.available = true;
                    if (s.name === "")
                        s.name = parsed[0].id;
                }
            }
        }
    }
}
