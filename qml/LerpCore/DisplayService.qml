pragma Singleton

import QtQml
import QtQuick
import Quickshell
import Quickshell.Hyprland
import Quickshell.Io
import LerpSystem

Scope {
    id: service

    property var displays: ({ primary: "", modes: {}, geometry: {} })
    property var monList: []
    property string pendingOut: ""
    property string pendingPrev: ""
    property string pendingMode: ""
    property string pendingPos: ""
    property real pendingScale: 1
    property string pendingPrevPos: ""
    property real pendingPrevScale: 1
    property int revertLeft: 0
    property bool stateCorrupt: false
    property string monitorPrimary: ""

    readonly property string statePath: Paths.config("lerp/displays.json")

    FileView {
        id: stateFile
        path: service.statePath
        printErrors: false
        watchChanges: false
        onLoaded: service.readState()
        onLoadFailed: service.refresh()
    }

    Timer {
        id: refreshSoon
        interval: 700
        onTriggered: service.refresh()
    }

    Timer {
        id: eventReapply
        interval: 200
        onTriggered: {
            if (service.pendingOut === "")
                service.applySavedModes();
            else
                service.refresh();
        }
    }

    Timer {
        id: countdown
        interval: 1000
        repeat: true
        onTriggered: service.tick()
    }

    Connections {
        target: Hyprland
        ignoreUnknownSignals: true
        function onRawEvent(event) {
            var name = event && event.name ? String(event.name) : "";
            if (name === "configreloaded" || name === "monitoradded" || name === "monitoraddedv2")
                eventReapply.restart();
            else if (name === "monitorremoved" || name === "monitorremovedv2")
                refreshSoon.restart();
        }
    }

    function plainObject(value) {
        return value !== null && typeof value === "object" && !Array.isArray(value);
    }

    function readState() {
        var parsed;
        try {
            parsed = JSON.parse(stateFile.text());
        } catch (failure) {
            stateCorrupt = true;
            console.warn("DisplayService: displays.json is unreadable");
            applySavedModes();
            return;
        }
        if (!plainObject(parsed)) {
            stateCorrupt = true;
            console.warn("DisplayService: displays.json is not an object");
            applySavedModes();
            return;
        }
        displays = parsed;
        stateCorrupt = false;
        applySavedModes();
    }

    function save() {
        if (stateCorrupt) {
            console.warn("DisplayService: refusing to replace a corrupt state file");
            return;
        }
        stateFile.setText(JSON.stringify(displays, null, 2));
    }

    function refresh() {
        try {
            monList = JSON.parse(HyprlandRequest.request(Hyprland.requestSocketPath, "j/monitors"));
        } catch (failure) {
            // Keep the previous snapshot.
        }
    }

    function modeOf(monitor) {
        return monitor.width + "x" + monitor.height + "@" + Number(monitor.refreshRate).toFixed(2);
    }

    function modeKey(mode) {
        if (typeof mode !== "string")
            return "";
        var shape = /^(\d+)x(\d+)@(\d+(?:\.\d+)?)$/.exec(mode.trim().replace(/hz$/i, ""));
        if (shape === null)
            return "";
        return shape[1] + "x" + shape[2] + "@" + Number(shape[3]).toFixed(2);
    }

    function modeValid(monitor, mode) {
        var text = typeof mode === "string" ? mode.trim().toLowerCase() : "";
        if (text === "preferred" || text === "highres" || text === "highrr"
                || text === "auto" || text === "current")
            return true;
        var key = modeKey(mode);
        if (key === "")
            return false;
        if (!monitor)
            return true;
        if (key === modeKey(modeOf(monitor)))
            return true;
        var available = monitor.availableModes;
        if (!available || available.length === 0)
            return true;
        for (var index = 0; index < available.length; index++) {
            if (modeKey(available[index]) === key)
                return true;
        }
        return false;
    }

    function posValid(pos) {
        return typeof pos === "string" && /^(auto|-?\d+x-?\d+)$/.test(pos.trim());
    }

    function scaleValid(scale) {
        return typeof scale === "number" && isFinite(scale) && scale > 0;
    }

    function bitdepthValid(value) {
        var n = Number(value);
        return n === 8 || n === 10;
    }

    function cmValid(value) {
        if (typeof value !== "string")
            return false;
        var v = value.trim().toLowerCase();
        return v === "" || v === "auto" || v === "srgb" || v === "wide"
            || v === "hdr" || v === "hdredid" || v === "dcip3" || v === "dp3" || v === "adobe";
    }

    function vrrValid(value) {
        var n = Number(value);
        return n === 0 || n === 1 || n === 2;
    }

    function savedOptionsFor(out) {
        if (!plainObject(displays) || !plainObject(displays.options))
            return null;
        var o = displays.options[out];
        return plainObject(o) ? o : null;
    }

    function luaString(value) {
        return String(value || "").split("\\").join("\\\\").split('"').join('\\"');
    }

    function emitMonitor(out, mode, pos, scale, opts) {
        var o = plainObject(opts) ? opts : savedOptionsFor(out);
        var extra = "";
        if (o) {
            if (bitdepthValid(o.bitdepth))
                extra += ", bitdepth = " + Number(o.bitdepth);
            if (typeof o.cm === "string" && o.cm.trim() !== "" && cmValid(o.cm))
                extra += ', cm = "' + luaString(o.cm.trim().toLowerCase()) + '"';
            if (vrrValid(o.vrr))
                extra += ", vrr = " + Number(o.vrr);
        }
        var reply = HyprlandRequest.request(Hyprland.requestSocketPath,
            'eval hl.monitor({ output = "' + luaString(out)
            + '", mode = "' + luaString(mode)
            + '", position = "' + luaString(pos)
            + '", scale = ' + Number(scale) + extra + ' })');
        if (reply && reply !== "ok")
            console.warn("DisplayService: monitor eval failed for " + out + ": " + reply);
        refreshSoon.restart();
    }

    function primaryScreen() {
        var screens = Quickshell.screens;
        if (!screens || screens.length === 0)
            return null;
        if (monitorPrimary) {
            for (var i = 0; i < screens.length; i++) {
                if (screens[i].name === monitorPrimary)
                    return screens[i];
            }
        }
        return screens[0];
    }

    function monitorFor(name) {
        var total = monList ? monList.length : 0;
        for (var index = 0; index < total; index++) {
            if (monList[index] && monList[index].name === name)
                return monList[index];
        }
        return null;
    }

    function reachableMonitor(out) {
        var monitor = monitorFor(out);
        if (!monitor && (!monList || monList.length === 0)) {
            refresh();
            monitor = monitorFor(out);
        }
        if (!monitor)
            console.warn("DisplayService: cannot reach output " + out);
        return monitor;
    }

    function geometryOf(monitor) {
        return { pos: monitor.x + "x" + monitor.y, scale: monitor.scale };
    }

    function applyMode(out, mode) {
        var monitor = monitorFor(out);
        if (!monitor) {
            console.warn("DisplayService: no monitor named " + out);
            return;
        }
        if (!modeValid(monitor, mode)) {
            console.warn("DisplayService: mode is not available for " + out);
            return;
        }
        var geometry = geometryOf(monitor);
        emitMonitor(out, mode, geometry.pos, geometry.scale);
    }

    function tryGeometry(out, mode, pos, scale) {
        var monitor = reachableMonitor(out);
        if (!monitor)
            return;
        if (!modeValid(monitor, mode)) {
            console.warn("DisplayService: rejected mode " + mode);
            return;
        }
        if (!posValid(pos)) {
            console.warn("DisplayService: rejected position " + pos);
            return;
        }
        if (!scaleValid(scale)) {
            console.warn("DisplayService: rejected scale " + scale);
            return;
        }

        if (pendingOut !== "" && pendingOut !== out)
            revertMode();

        if (pendingOut !== out) {
            var previous = geometryOf(monitor);
            pendingPrev = modeOf(monitor);
            pendingPrevPos = previous.pos;
            pendingPrevScale = previous.scale;
        }

        pendingOut = out;
        pendingMode = mode;
        pendingPos = pos;
        pendingScale = scale;
        emitMonitor(out, mode, pos, scale);
        revertLeft = 15;
        countdown.restart();
    }

    function tryMode(out, mode) {
        var monitor = reachableMonitor(out);
        if (!monitor)
            return;
        if (!modeValid(monitor, mode)) {
            console.warn("DisplayService: rejected mode " + mode);
            return;
        }
        var geometry = geometryOf(monitor);
        tryGeometry(out, mode, geometry.pos, geometry.scale);
    }

    function tryPosition(out, pos) {
        var monitor = reachableMonitor(out);
        if (!monitor)
            return;
        if (!posValid(pos)) {
            console.warn("DisplayService: rejected position " + pos);
            return;
        }
        tryGeometry(out, modeOf(monitor), pos, geometryOf(monitor).scale);
    }

    function tryScale(out, scale) {
        var monitor = reachableMonitor(out);
        if (!monitor)
            return;
        if (!scaleValid(scale)) {
            console.warn("DisplayService: rejected scale " + scale);
            return;
        }
        tryGeometry(out, modeOf(monitor), geometryOf(monitor).pos, scale);
    }

    function setScale(out, scale) {
        var monitor = reachableMonitor(out);
        if (!monitor)
            return;
        if (!scaleValid(scale)) {
            console.warn("DisplayService: rejected scale " + scale);
            return;
        }
        if (pendingOut === out) {
            tryGeometry(out, pendingMode, pendingPos, scale);
            return;
        }
        var mode = modeOf(monitor);
        var pos = geometryOf(monitor).pos;
        emitMonitor(out, mode, pos, scale);
        var merged = completeState();
        var modes = Object.assign({}, merged.modes);
        var geometry = Object.assign({}, merged.geometry);
        modes[out] = mode;
        geometry[out] = { pos: pos, scale: scale };
        merged.modes = modes;
        merged.geometry = geometry;
        displays = merged;
        save();
    }

    function setOption(out, key, value) {
        var monitor = reachableMonitor(out);
        if (!monitor)
            return;
        var k = String(key || "").trim();
        var merged = completeState();
        var options = plainObject(merged.options) ? Object.assign({}, merged.options) : {};
        var cur = plainObject(options[out]) ? Object.assign({}, options[out]) : {};

        if (k === "bitdepth") {
            var b = Number(value);
            if (!bitdepthValid(b)) {
                console.warn("DisplayService: rejected bitdepth " + value);
                return;
            }
            cur.bitdepth = b;
        } else if (k === "cm") {
            var cm = String(value || "").trim().toLowerCase();
            if (!cmValid(cm)) {
                console.warn("DisplayService: rejected cm " + value);
                return;
            }
            if (cm === "")
                delete cur.cm;
            else
                cur.cm = cm;
            // Enabling HDR requires 10-bit to avoid Hyprland's 8-bit banding warning.
            if ((cm === "hdr" || cm === "hdredid") && cur.bitdepth !== 10)
                cur.bitdepth = 10;
        } else if (k === "vrr") {
            var v = Number(value);
            if (!vrrValid(v)) {
                console.warn("DisplayService: rejected vrr " + value);
                return;
            }
            cur.vrr = v;
        } else {
            console.warn("DisplayService: unknown display option " + k);
            return;
        }

        var mode = pendingOut === out ? pendingMode : modeOf(monitor);
        var pos = pendingOut === out ? pendingPos : geometryOf(monitor).pos;
        var scale = pendingOut === out ? pendingScale : geometryOf(monitor).scale;
        emitMonitor(out, mode, pos, scale, cur);

        var modes = Object.assign({}, merged.modes);
        var geometry = Object.assign({}, merged.geometry);
        modes[out] = mode;
        geometry[out] = { pos: pos, scale: scale };
        options[out] = cur;
        merged.modes = modes;
        merged.geometry = geometry;
        merged.options = options;
        displays = merged;
        save();
    }

    function completeState() {
        var source = plainObject(displays) ? displays : {};
        return Object.assign({ primary: "", modes: {}, geometry: {} }, source, {
            primary: typeof source.primary === "string" ? source.primary : "",
            modes: plainObject(source.modes) ? source.modes : {},
            geometry: plainObject(source.geometry) ? source.geometry : {}
        });
    }

    function keepMode() {
        countdown.stop();
        var merged = completeState();
        if (pendingOut !== "") {
            var modes = Object.assign({}, merged.modes);
            var geometry = Object.assign({}, merged.geometry);
            modes[pendingOut] = pendingMode;
            geometry[pendingOut] = { pos: pendingPos, scale: pendingScale };
            merged.modes = modes;
            merged.geometry = geometry;
        }
        displays = merged;
        save();
        pendingOut = "";
        pendingMode = "";
    }

    function revertMode() {
        countdown.stop();
        if (pendingOut !== "" && pendingPrev !== "") {
            emitMonitor(pendingOut, pendingPrev,
                pendingPrevPos !== "" ? pendingPrevPos : "auto",
                pendingPrevScale ? pendingPrevScale : 1);
        }
        pendingOut = "";
        pendingMode = "";
    }

    function tick() {
        revertLeft -= 1;
        if (revertLeft <= 0)
            revertMode();
    }

    function applySavedModes() {
        var modes = displays.modes;
        var geometries = displays.geometry || {};
        for (var output in modes) {
            var stored = modes[output];
            var mode = typeof stored === "string" ? stored.trim() : "";
            var word = mode.toLowerCase();
            var keyword = word === "preferred" || word === "highres"
                || word === "highrr" || word === "auto";
            if (!keyword && modeKey(mode) === "") {
                console.warn("DisplayService: skipping saved mode for " + output);
                continue;
            }
            var geometry = geometries[output] || {};
            var position = posValid(geometry.pos) ? geometry.pos : "auto";
            var factor = Number(geometry.scale);
            emitMonitor(output, mode, position, scaleValid(factor) ? factor : 1);
        }
        if (typeof displays.primary === "string" && displays.primary !== "")
            monitorPrimary = displays.primary;
        refresh();
    }

    function setPrimary(name) {
        var merged = completeState();
        merged.primary = name;
        displays = merged;
        save();
        monitorPrimary = name;
        Settings.patch("dock", { monitor: name });
    }
}
