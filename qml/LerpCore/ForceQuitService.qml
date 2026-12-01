pragma Singleton
// Tracks running GUI applications and hung-window alerts for ForceQuitDialog.
import QtQuick
import Quickshell
import Quickshell.Io
import Quickshell.Hyprland

Scope {
    id: root

    property bool open: false
    property string mode: "manager"   // "manager" | "alert"
    property var apps: []
    property var hungPids: ({})
    property var alertTarget: ({ appClass: "", title: "", pid: 0, address: "" })
    property var signaledPids: ({})

    function openManager() {
        mode = "manager";
        open = true;
        refresh();
    }

    function toggleManager() {
        if (open && mode === "manager") close();
        else openManager();
    }

    function openAlert(appClass, title, pid, address) {
        var p = parseInt(pid, 10) || 0;
        if (p > 0) {
            var next = Object.assign({}, hungPids);
            next[p] = true;
            hungPids = next;
        }
        alertTarget = {
            appClass: String(appClass || "Application"),
            title: String(title || appClass || "Application"),
            pid: p,
            address: String(address || "")
        };
        mode = "alert";
        open = true;
    }

    function clearHung(pid, address) {
        var p = parseInt(pid, 10) || 0;
        if (p > 0 && hungPids[p]) {
            var next = Object.assign({}, hungPids);
            delete next[p];
            hungPids = next;
        }
        if (open && mode === "alert") {
            if ((p > 0 && alertTarget.pid === p) || (address && alertTarget.address === String(address)))
                close();
        }
    }

    function close() {
        open = false;
    }

    function refresh() {
        if (!scanProc.running) {
            scanProc.buf = "";
            scanProc.running = true;
        }
    }

    function forceQuitPid(pid, hard) {
        var p = parseInt(pid, 10) || 0;
        if (p <= 1) return;
        var force = !!hard || !!signaledPids[p];
        var next = Object.assign({}, signaledPids);
        next[p] = true;
        signaledPids = next;
        Quickshell.execDetached(["kill", force ? "-KILL" : "-TERM", String(p)]);
        if (mode === "alert" && alertTarget.pid === p)
            close();
        else
            refreshSoon.restart();
    }

    readonly property string scanScript: [
        'hyprctl clients -j 2>/dev/null | jq -c \'[.[] | select(.pid > 1) | {pid:.pid, cls:(.class // .initialClass // "App"), title:(.title // ""), addr:(.address // "")}]\' | while IFS= read -r line; do',
        '  printf "%s\\n" "$line"',
        'done'
    ].join("\n")

    function parseClients(raw) {
        var list = [];
        try { list = JSON.parse(raw || "[]"); } catch (e) { return; }
        if (!Array.isArray(list)) return;

        var byPid = {};
        var out = [];
        for (var i = 0; i < list.length; i++) {
            var c = list[i];
            if (!c || !(c.pid > 1)) continue;
            var key = String(c.pid);
            if (!byPid[key]) {
                byPid[key] = {
                    pid: c.pid,
                    appClass: String(c.cls || "Application"),
                    title: String(c.title || c.cls || "Application"),
                    windowCount: 1,
                    rssMb: parseInt(c.rssMb, 10) || 0,
                    hung: !!hungPids[c.pid]
                };
                out.push(byPid[key]);
            } else {
                byPid[key].windowCount += 1;
            }
        }
        out.sort(function (a, b) {
            if (a.hung !== b.hung) return a.hung ? -1 : 1;
            return a.appClass.toLowerCase().localeCompare(b.appClass.toLowerCase());
        });
        apps = out;
    }

    Process {
        id: scanProc
        property string buf: ""
        command: [
            "sh", "-c",
            'hyprctl clients -j 2>/dev/null | jq -c \'.[] | select(.pid > 1) | {pid:.pid, cls:(.class // .initialClass // "App"), title:(.title // ""), addr:(.address // "")}\' | while IFS= read -r row; do '
            + 'pid=$(printf "%s" "$row" | jq -r .pid); '
            + 'rss=0; if [ -r "/proc/$pid/statm" ]; then pages=$(awk \'{print $2}\' "/proc/$pid/statm" 2>/dev/null || echo 0); rss=$((pages * 4 / 1024)); fi; '
            + 'printf "%s" "$row" | jq -c --argjson rss "$rss" \'. + {rssMb:$rss}\'; '
            + 'done | jq -s .'
        ]
        stdout: SplitParser { splitMarker: ""; onRead: data => scanProc.buf += data }
        onExited: {
            root.parseClients(scanProc.buf);
            scanProc.buf = "";
        }
    }

    Timer {
        id: pollTimer
        interval: 2500
        repeat: true
        running: root.open && root.mode === "manager"
        onTriggered: root.refresh()
    }

    Timer {
        id: refreshSoon
        interval: 300
        running: false
        onTriggered: root.refresh()
    }

    Connections {
        target: Hyprland
        function onRawEvent(event) {
            if (event.name === "windowunresponsive") {
                var p = String(event.data || "").split(",");
                root.openAlert(p[2] || "Application", p[3] || p[2] || "Application", p[1] || 0, p[0] || "");
            } else if (event.name === "windowresponsive") {
                var r = String(event.data || "").split(",");
                root.clearHung(r[1] || 0, r[0] || "");
            }
        }
    }

    IpcHandler {
        target: "forcequit"
        function open(): void { root.openManager(); }
        function toggle(): void { root.toggleManager(); }
        function close(): void { root.close(); }
        function alert(appClass: string, title: string, pid: int): void {
            root.openAlert(appClass, title, pid, "");
        }
    }
}
