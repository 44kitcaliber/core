import QtQuick

// The object a plugin entry receives as `ctx`: the shared settings and the
// plugin's own surfaces. Only trusted, first-party entries get the host facade.
QtObject {
    id: ctx

    property string pluginId: ""
    property var manifest: null
    property string pluginDir: ""
    property var host: null
    property bool _firstParty: false
    property bool _notifyWarned: false
    property string _heldPluginId: ""
    property bool _destroyed: false
    property var _settings: null

    readonly property bool firstParty: _firstParty
    readonly property var capabilities: {
        var declared = ctx.manifest && Array.isArray(ctx.manifest.capabilities) ? ctx.manifest.capabilities : [];
        return Object.freeze(declared.slice());
    }
    readonly property var settingDefaults: {
        var value = ctx.manifest && ctx.manifest.settings ? ctx.manifest.settings.defaults : null;
        return value && typeof value === "object" && !Array.isArray(value) ? value : ({});
    }
    readonly property var settings: ctx._settings
    readonly property var theme: {
        var bar = Settings.generation >= 0 ? Settings.bar : null;
        var glass = Settings.glass;
        return {
            dark: bar ? bar.darkMode !== false : true,
            accent: bar && typeof bar.accent === "string" && bar.accent !== "" ? bar.accent : "#0A84FF",
            fontFamily: bar && typeof bar.fontFamily === "string" && bar.fontFamily !== "" ? bar.fontFamily : "Inter",
            reduceMotion: !!(bar && bar.reduceMotion === true),
            highContrast: !!(bar && bar.highContrast === true),
            reduceTransparency: !!(glass && glass.reduceTransparency === true)
        };
    }
    readonly property var system: {
        return {
            audio: ctx.can("audio") ? {
                volume: Number(AudioService.volume || 0),
                muted: AudioService.muted === true
            } : null,
            network: ctx.can("network") ? {
                wifiOn: NetworkService.wifiOn === true,
                connected: NetworkService.ethernetUp === true || NetworkService.activeWifi !== null || String(NetworkService.wifiSsid || "") !== "",
                ssid: String(NetworkService.wifiSsid || "")
            } : null,
            bluetooth: ctx.can("bluetooth") ? {
                powered: BluetoothService.on === true
            } : null,
            capture: ctx.can("capture") ? {
                recording: PrivacyService.recording === true,
                recSecs: Number(PrivacyService.recSecs || 0)
            } : null
        };
    }

    function _refreshSettings() {
        if (ctx._destroyed || ctx.pluginId === "") {
            ctx._settings = null;
            return;
        }
        ctx._settings = Plugins.settingsFor(ctx.pluginId, ctx.settingDefaults);
    }

    function _syncHold() {
        var nextId = ctx._destroyed ? "" : String(ctx.pluginId || "");
        if (ctx._heldPluginId === nextId)
            return;
        var prevId = ctx._heldPluginId;
        ctx._heldPluginId = nextId;
        var registry = Plugins.settingsRegistry;
        if (nextId !== "" && registry && typeof registry.acquire === "function")
            registry.acquire(nextId, ctx.settingDefaults);
        if (prevId !== "" && registry && typeof registry.releaseHolder === "function")
            registry.releaseHolder(prevId);
    }

    property Connections _registrySignals: Connections {
        target: Plugins.settingsRegistry
        function onRevisionChanged() { ctx._refreshSettings(); }
    }

    onPluginIdChanged: {
        ctx._syncHold();
        ctx._refreshSettings();
    }
    onSettingDefaultsChanged: ctx._refreshSettings()
    Component.onCompleted: {
        ctx._syncHold();
        ctx._refreshSettings();
    }
    Component.onDestruction: {
        ctx._destroyed = true;
        ctx._syncHold();
        ctx._settings = null;
    }

    function can(name) {
        return ctx.capabilities.indexOf(name) >= 0;
    }

    function log(message) {
        console.log("[plugin " + ctx.pluginId + "]", message);
    }

    function notify(title, body) {
        if (!ctx.can("notifications")) {
            if (!ctx._notifyWarned) {
                ctx._notifyWarned = true;
                console.warn("[plugin " + ctx.pluginId + "] notify() needs the notifications capability");
            }
            return;
        }
        NotificationService.post(ctx.textOf(title), ctx.textOf(body), "Lerp");
    }

    function osd(icon, label, value) {
        Plugins.requestOsd(ctx.textOf(icon), ctx.textOf(label), value === undefined ? -1 : Number(value));
    }

    function textOf(value) {
        return value === undefined || value === null ? "" : String(value);
    }

    function getSetting(key) {
        return ctx.settings ? ctx.settings.get(key) : undefined;
    }

    function setSetting(key, value) {
        return ctx.settings ? ctx.settings.set(key, value) : false;
    }

    function resetSettings() {
        if (ctx.settings)
            ctx.settings.reset();
    }

    function openCalendar() {
        if (ctx.firstParty && ctx.host && typeof ctx.host.openCalendar === "function")
            ctx.host.openCalendar();
    }

    function openNotifications() {
        if (ctx.firstParty && ctx.host && typeof ctx.host.openNotifications === "function")
            ctx.host.openNotifications();
    }

    function openPanel(payload) {
        var panel = Plugins.panelFor(ctx.pluginId);
        if (panel && typeof panel.open === "function")
            panel.open(payload === undefined ? "" : payload);
    }

    function closePanel() {
        var panel = Plugins.panelFor(ctx.pluginId);
        if (panel && typeof panel.closePanel === "function")
            panel.closePanel();
    }

    function openOverlay(payload) {
        var overlay = Plugins.overlayFor(ctx.pluginId);
        if (overlay && typeof overlay.open === "function")
            overlay.open(payload === undefined ? "" : payload);
    }

    function closeOverlay() {
        var overlay = Plugins.overlayFor(ctx.pluginId);
        if (overlay && typeof overlay.close === "function")
            overlay.close();
    }

    function openMenu(payload) {
        var menu = Plugins.menuFor(ctx.pluginId);
        if (menu && typeof menu.open === "function")
            menu.open(payload === undefined ? "" : payload);
    }

    function closeMenu() {
        var menu = Plugins.menuFor(ctx.pluginId);
        if (menu && typeof menu.close === "function")
            menu.close();
    }
}
