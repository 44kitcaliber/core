pragma Singleton
// The plugin registry. Scanner rows become descriptors; duplicates, trust and
// enabled state are resolved, and each contribution kind is published as a list
// for its host to bind to.
import QtQuick
import Quickshell
import Quickshell.Io
import LerpPlugins
import "plugins/Manifest.js" as Manifest
import "plugins/Placement.js" as Placement
import "plugins/Registry.js" as Registry

Scope {
    id: root

    readonly property string configHome: Paths.configHome
    readonly property string userDir: root.configHome + "/lerp/plugins"
    readonly property string builtinDir: Paths.fromFileUrl(Qt.resolvedUrl("plugins/builtin"))
    // Published registry: discovery order, duplicate winners only.
    property var plugins: []
    property var panelMap: ({})
    property var overlayMap: ({})
    property var menuMap: ({})
    property var serviceMap: ({})

    property PluginSettingsRegistry settingsRegistry: PluginSettingsRegistry {}
    property var commandHost: null
    property var searchHost: null
    property var controlTileHost: null

    signal osdRequested(string icon, string label, real value)

    property bool scanning: false
    property int generation: 0
    property string lastError: ""

    property var pendingRaw: []
    property bool rescanRequested: false
    property var collectCache: ({})

    readonly property var placements: {
        Settings.generation; var st = Settings.plugins;
        return st && Array.isArray(st.placements) ? st.placements : [];
    }
    readonly property string themeSelection: {
        Settings.generation; var st = Settings.plugins;
        return st && typeof st.theme === "string" ? st.theme : "";
    }

    // Each list holds the valid, enabled plugins that declare the kind and an entry for it.
    readonly property var barWidgets: { root.generation; return root.collect("bar-widget", "barWidget"); }
    readonly property var settingsPages: { root.generation; return root.collect("settings-page", "settingsPage"); }
    readonly property var commands: { root.generation; return root.collect("command", "command"); }
    readonly property var panels: { root.generation; return root.collect("panel", "panel"); }
    readonly property var dockItems: { root.generation; return root.collect("dock-item", "dockItem"); }
    readonly property var desktopWidgets: { root.generation; return root.collect("desktop-widget", "desktopWidget"); }
    readonly property var overlays: { root.generation; return root.collect("overlay", "overlay"); }
    readonly property var menus: { root.generation; return root.collect("menu", "menu"); }
    readonly property var services: { root.generation; return root.collect("service", "service"); }
    readonly property var ipcPlugins: { root.generation; return root.collect("ipc", "ipc"); }
    readonly property var themes: { root.generation; return root.collect("theme", "theme"); }
    readonly property var controlTiles: { root.generation; return root.collect("control-tile", "controlTile"); }
    readonly property var searchProviders: { root.generation; return root.collect("search-provider", "searchProvider"); }

    readonly property var barWidgetPlacements: {
        root.generation;
        var defaults = ({});
        var widgets = root.barWidgets;
        for (var i = 0; i < widgets.length; i++)
            defaults[widgets[i].id] = root.defaultBarSection(widgets[i]);
        return Placement.resolve(root.placements, widgets, defaults);
    }

    function reload() {
        if (root.scanning) {
            root.rescanRequested = true;
            return;
        }
        root.pendingRaw = [];
        root.lastError = "";
        root.scanning = true;
        PluginScanner.scan(root.userDir, root.builtinDir);
    }

    function onEntry(json) {
        var row = json;
        if (typeof row === "string") {
            try {
                row = JSON.parse(row);
            } catch (e) {
                root.lastError = "scan: " + e;
                return;
            }
        }
        if (!row || typeof row !== "object" || Array.isArray(row) || typeof row.dir !== "string" || row.dir === "")
            return;
        try {
            root.pendingRaw.push(root.makeDescriptor(row));
        } catch (e) {
            root.pendingRaw.push({
                id: row.dir, name: row.dir, version: "", dir: row.dir, builtin: row.builtin === true,
                required: false, trusted: false, manifest: ({}), error: "descriptor: " + e,
                warnings: [], enabled: false, entryUrl: "", settingsEntryUrl: "", panelEntryUrl: "",
                dockEntryUrl: "", desktopEntryUrl: "", commandEntryUrl: "", overlayEntryUrl: "",
                menuEntryUrl: "", serviceEntryUrl: "", ipcEntryUrl: "", themeEntryUrl: "",
                controlTileEntryUrl: "", searchProviderEntryUrl: "", desktopWidget: ({})
            });
        }
    }

    function finishScan() {
        var resolved = Registry.resolveDuplicates(root.pendingRaw);
        for (var i = 0; i < resolved.duplicates.length; i++)
            console.warn("[plugins] " + resolved.duplicates[i].warning);
        root.plugins = Registry.resolveTrust(resolved.plugins);
        root.pendingRaw = [];
        root.generation++;
        root.scanning = false;
        Qt.callLater(function () { root.releaseRemovedStores(root.plugins); });
        if (root.rescanRequested) {
            root.rescanRequested = false;
            root.reload();
        }
    }

    function isObject(value) {
        return value !== null && typeof value === "object" && !Array.isArray(value);
    }

    function makeDescriptor(raw) {
        var manifest = isObject(raw.manifest) ? raw.manifest : ({});
        var id = typeof manifest.id === "string" && manifest.id !== "" ? manifest.id : raw.dir;
        var d = {
            id: id,
            name: typeof manifest.name === "string" && manifest.name !== "" ? manifest.name : id,
            version: typeof manifest.version === "string" && manifest.version !== "" ? manifest.version : "",
            dir: raw.dir,
            builtin: raw.builtin === true,
            required: manifest.required === true,
            trusted: raw.builtin === true,
            manifest: manifest,
            error: "",
            warnings: [],
            enabled: false
        };

        if (typeof raw.error === "string" && raw.error !== "") {
            d.error = "manifest: " + raw.error;
        } else {
            var check = Manifest.validate(raw.manifest, raw.dir, d.builtin);
            if (check.ok !== true)
                d.error = Array.isArray(check.errors) && check.errors.length > 0 ? check.errors.join("; ") : "manifest: invalid";
            if (Array.isArray(check.warnings))
                d.warnings = check.warnings.slice();
        }

        var ep = isObject(manifest.entryPoints) ? manifest.entryPoints : ({});
        d.entryUrl = ep.barWidget ? root.entryUrlFor(d.dir, ep.barWidget) : "";
        d.settingsEntryUrl = ep.settingsPage ? root.entryUrlFor(d.dir, ep.settingsPage) : "";
        d.panelEntryUrl = ep.panel ? root.entryUrlFor(d.dir, ep.panel) : "";
        d.dockEntryUrl = ep.dockItem ? root.entryUrlFor(d.dir, ep.dockItem) : "";
        d.desktopEntryUrl = ep.desktopWidget ? root.entryUrlFor(d.dir, ep.desktopWidget) : "";
        d.commandEntryUrl = ep.command ? root.entryUrlFor(d.dir, ep.command) : "";
        d.overlayEntryUrl = ep.overlay ? root.entryUrlFor(d.dir, ep.overlay) : "";
        d.menuEntryUrl = ep.menu ? root.entryUrlFor(d.dir, ep.menu) : "";
        d.serviceEntryUrl = ep.service ? root.entryUrlFor(d.dir, ep.service) : "";
        d.ipcEntryUrl = ep.ipc ? root.entryUrlFor(d.dir, ep.ipc) : "";
        d.themeEntryUrl = ep.theme ? root.entryUrlFor(d.dir, ep.theme) : "";
        d.controlTileEntryUrl = ep.controlTile ? root.entryUrlFor(d.dir, ep.controlTile) : "";
        d.searchProviderEntryUrl = ep.searchProvider ? root.entryUrlFor(d.dir, ep.searchProvider) : "";
        var dw = isObject(manifest.desktopWidget) ? manifest.desktopWidget : null;
        if (dw) {
            var desktopMeta = ({});
            if (typeof dw.x === "number") desktopMeta.x = dw.x;
            if (typeof dw.y === "number") desktopMeta.y = dw.y;
            if (typeof dw.width === "number") desktopMeta.width = dw.width;
            if (typeof dw.height === "number") desktopMeta.height = dw.height;
            if (typeof dw.resizable === "boolean") desktopMeta.resizable = dw.resizable;
            if (typeof dw.draggable === "boolean") desktopMeta.draggable = dw.draggable;
            if (typeof dw.minWidth === "number") desktopMeta.minWidth = dw.minWidth;
            if (typeof dw.minHeight === "number") desktopMeta.minHeight = dw.minHeight;
            if (Array.isArray(dw.sizes)) desktopMeta.sizes = dw.sizes.slice();
            d.desktopWidget = desktopMeta;
        } else {
            d.desktopWidget = ({});
        }
        d.enabled = Registry.isEnabled(d, root.settingsState());
        return d;
    }

    function entryUrlFor(dir, entryPath) {
        var parts = (dir + "/" + entryPath).split("/");
        for (var i = 0; i < parts.length; i++)
            parts[i] = encodeURIComponent(parts[i]);
        return "file://" + parts.join("/");
    }

    function settingsState() {
        var st = Settings.plugins;
        return isObject(st) ? st : ({});
    }

    function isEnabled(descriptor) {
        return Registry.isEnabled(descriptor, root.settingsState());
    }

    function setEnabled(id, on) {
        var pid = String(id || "");
        if (pid === "")
            return;
        var descriptor = root.byId(pid);
        if (descriptor && descriptor.required === true && on !== true)
            return;
        if (!descriptor)
            descriptor = { id: pid, builtin: false, required: false, error: "", manifest: ({}) };
        var next = Registry.setEnabledState(root.settingsState(), descriptor, on === true);
        Settings.patch("plugins", { enabled: next.enabled, disabled: next.disabled });
        root.refreshEnabled();
        root.generation++;
    }

    function refreshEnabled() {
        var state = root.settingsState();
        var changed = false;
        for (var i = 0; i < root.plugins.length; i++) {
            var d = root.plugins[i];
            if (!d)
                continue;
            var on = Registry.isEnabled(d, state);
            if (d.enabled !== on) {
                d.enabled = on;
                changed = true;
            }
        }
        if (changed)
            root.generation++;
    }

    function byId(id) {
        var pid = String(id || "");
        for (var i = 0; i < root.plugins.length; i++) {
            var d = root.plugins[i];
            if (d && d.id === pid)
                return d;
        }
        return null;
    }

    function settingsFor(id, defaults) {
        return settingsRegistry.get(id, defaults);
    }

    function setSetting(id, key, value) {
        var d = root.byId(id);
        if (!d || d.error)
            return false;
        var settings = d.manifest.settings;
        var defaults = settings && settings.defaults ? settings.defaults : ({});
        var store = root.settingsFor(id, defaults);
        if (!store)
            return false;
        return store.set(key, value) !== false;
    }

    function releaseRemovedStores(list) {
        var live = Object.create(null);
        for (var i = 0; i < list.length; i++) {
            if (list[i] && list[i].id)
                live[String(list[i].id)] = true;
        }
        var registry = root.settingsRegistry;
        if (!registry)
            return;
        if (registry._retired) {
            var liveIds = Object.keys(live);
            for (var k = 0; k < liveIds.length; k++) {
                if (Object.prototype.hasOwnProperty.call(registry._retired, liveIds[k]))
                    delete registry._retired[liveIds[k]];
            }
        }
        var stores = registry.stores;
        var ids = Object.keys(stores);
        for (var j = 0; j < ids.length; j++) {
            if (!Object.prototype.hasOwnProperty.call(live, ids[j]))
                registry.release(ids[j]);
        }
    }

    function sameDescriptors(a, b) {
        if (a.length !== b.length)
            return false;
        for (var i = 0; i < a.length; i++) {
            if (a[i] !== b[i])
                return false;
        }
        return true;
    }

    function entryUrlForDescriptor(d, entryKey) {
        if (!d)
            return "";
        if (entryKey === "barWidget") return d.entryUrl;
        if (entryKey === "settingsPage") return d.settingsEntryUrl;
        if (entryKey === "panel") return d.panelEntryUrl;
        if (entryKey === "dockItem") return d.dockEntryUrl;
        if (entryKey === "desktopWidget") return d.desktopEntryUrl;
        if (entryKey === "command") return d.commandEntryUrl;
        if (entryKey === "overlay") return d.overlayEntryUrl;
        if (entryKey === "menu") return d.menuEntryUrl;
        if (entryKey === "service") return d.serviceEntryUrl;
        if (entryKey === "ipc") return d.ipcEntryUrl;
        if (entryKey === "theme") return d.themeEntryUrl;
        if (entryKey === "controlTile") return d.controlTileEntryUrl;
        if (entryKey === "searchProvider") return d.searchProviderEntryUrl;
        return "";
    }

    function requestOsd(icon, label, value) {
        var ic = icon === undefined || icon === null ? "" : String(icon);
        var lbl = label === undefined || label === null ? "" : String(label);
        var num = Number(value);
        if (!isFinite(num))
            num = -1;
        root.osdRequested(ic, lbl, num);
    }

    function collect(kind, entryKey) {
        var result = [];
        for (var i = 0; i < root.plugins.length; i++) {
            var d = root.plugins[i];
            if (!d || d.error !== "" || d.enabled !== true)
                continue;
            var kinds = Array.isArray(d.manifest.kinds) ? d.manifest.kinds : [];
            if (kinds.indexOf(kind) < 0)
                continue;
            if (root.entryUrlForDescriptor(d, entryKey) === "")
                continue;
            result.push(d);
        }
        var key = kind + "/" + entryKey;
        var cached = root.collectCache[key];
        if (cached && root.sameDescriptors(cached, result))
            return cached;
        root.collectCache[key] = result;
        return result;
    }

    function defaultBarSection(descriptor) {
        var barWidget = descriptor.manifest.barWidget;
        return Placement.normalizeSection(barWidget ? barWidget.defaultSection : undefined, "right");
    }

    function placementFor(id) {
        var pid = String(id || "");
        var d = root.byId(pid);
        if (d)
            return Placement.effectiveFor(root.placements, pid, root.defaultBarSection(d));
        return Placement.placementFor(root.placements, pid);
    }

    function barWidgetsFor(section) {
        return Placement.forSection(root.barWidgetPlacements, section);
    }

    function setBarPlacement(id, section, index) {
        var result = Placement.setPlacement(root.placements, id, section, index);
        if (!result || result.ok !== true)
            return false;
        Settings.patch("plugins", { placements: result.placements });
        root.generation++;
        return true;
    }

    function selectTheme(id) {
        var pid = String(id || "");
        if (pid !== "" && !root.themes.some(theme => theme.id === pid)) {
            console.warn("[plugins] theme is not an enabled theme plugin: " + pid);
            return false;
        }
        Settings.patch("plugins", { theme: pid });
        root.generation++;
        return true;
    }

    function themesReport() {
        var requested = root.themeSelection;
        var list = root.themes;
        var selected = "";
        if (requested !== "") {
            if (list.some(theme => theme.id === requested))
                selected = requested;
            else if (list.length > 0)
                selected = String(list[0].id || "");
        }
        var rows = list.map(theme => ({
            id: theme.id,
            name: theme.name,
            version: theme.version,
            builtin: theme.builtin === true,
            selected: theme.id === selected
        }));
        return JSON.stringify({
            selected: selected,
            requested: requested,
            fellBack: selected !== requested,
            themes: rows
        });
    }

    function mapWith(map, id, item) {
        var next = Object.assign({}, map);
        next[id] = item;
        return next;
    }

    function mapWithout(map, id) {
        var next = Object.assign({}, map);
        delete next[id];
        return next;
    }

    function registerPanel(id, item) {
        if (!id || !item)
            return;
        root.panelMap = root.mapWith(root.panelMap, id, item);
    }

    function unregisterPanel(id, item) {
        var pid = String(id || "");
        var current = root.panelMap[pid];
        if (!current || (item && current !== item))
            return;
        root.panelMap = root.mapWithout(root.panelMap, pid);
    }

    function panelFor(id) {
        return root.panelMap[id] || null;
    }

    function registerOverlay(id, item) {
        if (!id || !item)
            return;
        root.overlayMap = root.mapWith(root.overlayMap, id, item);
    }

    function unregisterOverlay(id, item) {
        var pid = String(id || "");
        var current = root.overlayMap[pid];
        if (!current || (item && current !== item))
            return;
        root.overlayMap = root.mapWithout(root.overlayMap, pid);
    }

    function overlayFor(id) {
        return root.overlayMap[id] || null;
    }

    function registerMenu(id, item) {
        if (!id || !item)
            return;
        root.menuMap = root.mapWith(root.menuMap, id, item);
    }

    function unregisterMenu(id, item) {
        var pid = String(id || "");
        var current = root.menuMap[pid];
        if (!current || (item && current !== item))
            return;
        root.menuMap = root.mapWithout(root.menuMap, pid);
    }

    function menuFor(id) {
        return root.menuMap[id] || null;
    }

    function registerService(id, item) {
        if (!id || !item)
            return;
        root.serviceMap = root.mapWith(root.serviceMap, id, item);
    }

    function unregisterService(id, item) {
        if (!id || !item || root.serviceMap[id] !== item)
            return;
        root.serviceMap = root.mapWithout(root.serviceMap, id);
    }

    function serviceFor(id) { return root.serviceMap[id]; }

    // Shared by the panel, overlay and menu hosts.
    function surfaceCall(host, entry, method, arg) {
        if (!host || !host.descriptor || !entry || !method || method === "destroy" || typeof entry[method] !== "function")
            return { found: false };
        try {
            var value = arg === undefined || arg === null
                ? entry[method]()
                : entry[method](String(arg));
            if (value === undefined || value === null)
                return { found: true, value: null };
            return { found: true, value: String(value) };
        } catch (e) {
            console.log("[plugins] surface call " + method + " failed:", e);
            return { found: true, error: "error" };
        }
    }

    function surfaceOpen(host, entry, payload) {
        if (!host)
            return;
        if (host.opening)
            return;
        host.opening = true;
        try {
            if (entry && typeof entry.open === "function")
                entry.open(payload || "");
            if (host.focusOnOpen === true && entry && typeof entry.forceActiveFocus === "function")
                entry.forceActiveFocus();
        } catch (e) {
            console.log("[plugins] open hook failed:", e);
        }
        host.opening = false;
    }

    function surfaceClose(host, entry) {
        if (!host)
            return;
        if (host.closing) return;
        host.closing = true;
        try {
            host.closeNotified = true;
            if (entry && typeof entry.close === "function")
                entry.close();
        } catch (e) {
            console.log("[plugins] close hook failed:", e);
        }
        host.closing = false;
    }

    // Ignore transient writes such as */config.json plus VCS/staging folders.
    // inotify-tools is optional; the IPC reload command is the fallback.
    function watchLine(line) {
        var path = line.trim();
        if (path === "")
            return;
        if (path.endsWith("/config.json") || path.indexOf("/.git/") >= 0 || path.indexOf("/.staging/") >= 0)
            return;
        watchTimer.restart();
    }

    Timer {
        id: watchTimer
        interval: 250
        onTriggered: root.reload()
    }

    Process {
        command: ["sh", "-c",
            "command -v inotifywait >/dev/null 2>&1 || exit 0; " +
            "u=\"$1\"; b=\"$2\"; set --; " +
            "[ -d \"$u\" ] && set -- \"$@\" \"$u\"; " +
            "[ -d \"$b\" ] && set -- \"$@\" \"$b\"; " +
            "[ \"$#\" -gt 0 ] || exit 0; " +
            "exec inotifywait -m -r -e close_write,moved_to,create,delete --format '%w%f' \"$@\"",
            "sh", root.userDir, root.builtinDir]
        stdout: SplitParser {
            onRead: (line) => root.watchLine(line)
        }
        running: true
    }

    Connections {
        target: PluginScanner
        function onEntry(json) { root.onEntry(json); }
        function onFinished() { root.finishScan(); }
    }

    Connections {
        target: Settings
        function onGenerationChanged() { root.refreshEnabled(); }
        function onReadyChanged() { root.refreshEnabled(); }
    }

    onPluginsChanged: root.releaseRemovedStores(root.plugins)
    onLastErrorChanged: if (root.lastError !== "") console.warn("[plugins] " + root.lastError)
    onScanningChanged: console.log("[plugins] scanning " + (root.scanning ? "started" : "finished"))

    Component.onCompleted: root.reload()
}
