pragma Singleton
// Live, read/write view of the C++ SettingsStore. The store owns the file,
// defaults, validation, saving and per-monitor overlays.
import QtQuick
import SettingsCore

QtObject {
    id: root

    readonly property bool ready: SettingsStore.ready
    readonly property int generation: SettingsStore.generation

    readonly property var appearance: SettingsStore.appearance
    readonly property var glass: SettingsStore.glass
    readonly property var bar: SettingsStore.bar
    readonly property var dock: SettingsStore.dock
    readonly property var widgets: SettingsStore.widgets
    readonly property var tokens: SettingsStore.tokens
    readonly property var plugins: SettingsStore.plugins
    readonly property var titlebars: SettingsStore.titlebars

    function resolveGlassMode(g, profile) {
        if (!g || g.enabled === false || g.blurEnabled === false) return "none";
        if (g.reduceTransparency === true || profile === "lite" || g.style === "frost") return "frost";
        return "liquid";
    }

    // Reading generation re-evaluates bindings on this function after any store change.
    function glassMode() {
        SettingsStore.generation;
        var bar = SettingsStore.bar;
        var profile = bar && bar.profile !== undefined ? bar.profile : "full";
        return resolveGlassMode(SettingsStore.glass, profile);
    }

    function glassBlurOn() { return glassMode() !== "none" && SettingsStore.glass.blurEnabled !== false; }

    function get(section, key) { return SettingsStore.get(section, key); }
    function set(section, key, value) { return SettingsStore.set(section, key, value); }
    function patch(section, obj) { return SettingsStore.patch(section, obj); }
    function reset(section) { return SettingsStore.reset(section); }
    function reload() { return SettingsStore.reload(); }
    function flush() { SettingsStore.flush(); }

    function forScreen(section, screenName) { return SettingsStore.forScreen(section, screenName); }
    function setForScreen(section, screenName, key, value) { return SettingsStore.setForScreen(section, screenName, key, value); }

    function defaults(section) { return SettingsStore.defaults(section); }
    function defaultsBar() { return SettingsStore.defaults("bar"); }
    function defaultsDock() { return SettingsStore.defaults("dock"); }
    function defaultGlass() { return SettingsStore.defaults("glass"); }
    function defaultsWidgets() { return SettingsStore.defaults("widgets"); }
    function defaultsTitlebars() { return SettingsStore.defaults("titlebars"); }
    function defaultsPlugins() { return SettingsStore.defaults("plugins"); }
    function defaultTokens() { return SettingsStore.defaults("tokens"); }
}
