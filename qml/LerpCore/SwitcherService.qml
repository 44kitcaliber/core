// State behind the Alt+Tab switcher.
pragma Singleton
import QtQml
import QtQuick
import Quickshell
import Quickshell.Hyprland
import Quickshell.Io
import Quickshell.Wayland

Scope {
    id: root

    property bool swOpen: false
    property var swApps: []
    property int swIndex: 0
    property var swMru: []
    property var pending: null

    // Recently focused windows, newest first.
    function track() {
        var active = ToplevelManager.activeToplevel;
        if (!active || (swMru.length > 0 && swMru[0] === active))
            return;
        var mru = [active];
        for (var i = 0; i < swMru.length && mru.length < 60; i++) {
            if (swMru[i] !== active)
                mru.push(swMru[i]);
        }
        swMru = mru;
    }

    Connections {
        target: ToplevelManager
        function onActiveToplevelChanged() { root.track(); }
    }

    // The focused window first, then the most recently used, then the rest.
    function windowOrder() {
        var all = [];
        var source = ToplevelManager.toplevels.values;
        for (var i = 0; i < source.length; i++)
            all.push(source[i]);

        var candidates = [ToplevelManager.activeToplevel].concat(swMru, all);
        var order = [];
        for (var c = 0; c < candidates.length; c++) {
            var win = candidates[c];
            if (win && all.indexOf(win) >= 0 && order.indexOf(win) < 0)
                order.push(win);
        }
        return order;
    }
    // The app id, display name and icon shown for a window.
    function appInfo(win, cls) {
        if (cls === "org.quickshell")
            return { id: cls, name: "Lerp", icon: AppHelpers.logoPath };
        var entry = AppHelpers.lookup(cls) || {};
        return { id: cls, name: entry.name || cls, icon: entry.icon || "" };
    }

    // One entry per app, ordered by how recently its windows were used.
    function build() {
        var apps = [];
        var seen = {};
        var order = windowOrder();
        for (var o = 0; o < order.length; o++) {
            var win = order[o];
            var cls = win.appId || "";
            if (cls === "")
                continue;

            var info = appInfo(win, cls);
            if (seen[info.id] !== undefined) {
                apps[seen[info.id]].count++;
                continue;
            }
            seen[info.id] = apps.length;
            apps.push({ appId: info.id, cls: cls, name: info.name, icon: info.icon,
                        win: win, count: 1 });
        }
        return apps;
    }

    function icon(app) {
        if (app.icon)
            return AppHelpers.iconSrc(app.icon, 48);
        var path = Icons.src(app.appId, 48);
        if (!path)
            path = Icons.src(String(app.appId || "").toLowerCase(), 48);
        return path || AppHelpers.iconSrc("", 48);
    }

    function next(direction) {
        if (!swOpen) {
            var apps = build();
            if (apps.length === 0)
                return;
            swApps = apps;
            // Index 0 is the current app, so the first press selects the previous one.
            swIndex = 0;
            swOpen = true;
        }
        var count = swApps.length;
        swIndex = (swIndex + (direction >= 0 ? 1 : count - 1)) % count;
    }

    function select(index) {
        swIndex = index;
    }

    function cancel() {
        swOpen = false;
    }

    // The live window for an app entry: the same handle, else the same class.
    // Among the class matches the one with the same title wins.
    function liveWindow(app) {
        var windows = Hyprland.toplevels.values;
        for (var i = 0; i < windows.length; i++) {
            if (windows[i].wayland === app.win)
                return windows[i];
        }

        var cls = (app.cls || app.appId || "").toLowerCase();
        var title = app.win.title || "";
        var sameClass = null;
        for (var j = 0; j < windows.length; j++) {
            var info = windows[j].lastIpcObject || {};
            if (String(info["class"] || "").toLowerCase() !== cls)
                continue;
            if (String(info.title || "") === title)
                return windows[j];
            if (!sameClass)
                sameClass = windows[j];
        }
        return sameClass;
    }

    // Focus the selected app and close the switcher.
    function commit() {
        if (!swOpen)
            return;
        var app = swApps[swIndex];
        swOpen = false;
        if (!app || !app.win)
            return;

        try {
            Hyprland.refreshToplevels();
        } catch (e) {
        }

        var hit = liveWindow(app);
        if (!hit && !app.appId) {
            try {
                app.win.activate();
            } catch (e) {
            }
            return;
        }

        var address = "";
        var workspace = 0;
        if (hit) {
            address = String(hit.address);
            if (address.indexOf("0x") !== 0)
                address = "0x" + address;
            workspace = workspaceId(hit.workspace) || workspaceId((hit.lastIpcObject || {}).workspace);
        }
        focus(address, workspace, (app.cls || app.appId || "").replace(/[\\"']/g, ""));
    }

    function workspaceId(workspace) {
        return workspace && workspace.id > 0 ? workspace.id : 0;
    }

    // The dispatch is delayed slightly so the switcher surface is gone first.
    function focus(address, workspace, cls) {
        pending = { addr: address, ws: workspace, cls: cls };
        focusTimer.restart();
    }

    Timer {
        id: focusTimer
        interval: 60
        onTriggered: {
            var request = root.pending;
            root.pending = null;
            if (!request)
                return;
            if (request.ws > 0)
                Hyprland.dispatch('hl.dsp.focus({ workspace = "' + request.ws + '" })');
            if (request.addr)
                Hyprland.dispatch('hl.dsp.focus({ window = "address:' + request.addr + '" })');
            else
                Hyprland.dispatch('hl.dsp.focus({ window = "class:^(' + request.cls + ')$" })');
            Hyprland.dispatch('hl.dsp.window.bring_to_top()');
        }
    }

    IpcHandler {
        target: "switcher"
        function next(): void { root.next(1); }
        function prev(): void { root.next(-1); }
        function commit(): void { root.commit(); }
        function cancel(): void { root.cancel(); }
    }
}
