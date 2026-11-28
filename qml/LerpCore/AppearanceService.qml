pragma Singleton

import QtQuick
import Quickshell
import LerpSystem

Scope {
    id: root

    readonly property string appearanceMode: (Settings.bar && Settings.bar.appearanceMode) ? String(Settings.bar.appearanceMode) : "dark"
    readonly property bool darkMode: !(Settings.bar && Settings.bar.darkMode === false)

    property bool _syncedOnce: false

    function autoIsDark() {
        var h = new Date().getHours();
        return h < 6 || h >= 20;
    }

    function setAppearance(mode) {
        if (["light", "dark", "auto"].indexOf(mode) < 0) return;
        var dark = mode === "auto" ? autoIsDark() : mode === "dark";
        Settings.patch("bar", { darkMode: dark, appearanceMode: mode });
        syncDesktopTheme(dark);
    }

    function syncDesktopTheme(isDark) {
        var script = [
            'dark="$1"',
            'cfg="${XDG_CONFIG_HOME:-$HOME/.config}"',
            'data="${XDG_DATA_HOME:-$HOME/.local/share}"',
            'if [ -d "/usr/share/themes/adw-gtk3-dark" ] || [ -d "$data/themes/adw-gtk3-dark" ]; then',
            '  if [ "$dark" = "1" ]; then theme="adw-gtk3-dark"; else theme="adw-gtk3"; fi',
            'else',
            '  if [ "$dark" = "1" ]; then theme="Adwaita-dark"; else theme="Adwaita"; fi',
            'fi',
            'if [ "$dark" = "1" ]; then scheme="prefer-dark"; else scheme="prefer-light"; fi',
            'if command -v gsettings >/dev/null 2>&1; then',
            '  gsettings set org.gnome.desktop.interface color-scheme "$scheme" 2>/dev/null || true',
            '  gsettings set org.gnome.desktop.interface gtk-theme "$theme" 2>/dev/null || true',
            'fi',
            'update_ini() {',
            '  dir="$cfg/$1"; ini="$dir/settings.ini"; tmp="$ini.tmp.$$"',
            '  mkdir -p "$dir" || return 0',
            '  if [ -f "$ini" ]; then',
            '    awk -v val="$dark" \'',
            '      BEGIN { in_s = 0; seen_s = 0; wrote = 0 }',
            '      /^\\[Settings\\][ \\t\\r]*$/ { in_s = 1; seen_s = 1; print; next }',
            '      /^\\[/ { if (in_s && !wrote) { print "gtk-application-prefer-dark-theme=" val; wrote = 1 } in_s = 0; print; next }',
            '      in_s && /^[ \\t]*gtk-application-prefer-dark-theme[ \\t]*=/ { if (!wrote) { print "gtk-application-prefer-dark-theme=" val; wrote = 1 } next }',
            '      { print }',
            '      END { if (!seen_s) { print "[Settings]"; print "gtk-application-prefer-dark-theme=" val } else if (!wrote) { print "gtk-application-prefer-dark-theme=" val } }',
            '    \' "$ini" > "$tmp" && mv -f "$tmp" "$ini" || rm -f "$tmp"',
            '  else',
            '    printf \'[Settings]\\ngtk-application-prefer-dark-theme=%s\\n\' "$dark" > "$tmp" && mv -f "$tmp" "$ini" || rm -f "$tmp"',
            '  fi',
            '}',
            'update_ini gtk-3.0',
            'update_ini gtk-4.0'
        ].join("\n");
        Quickshell.execDetached(["sh", "-c", script, "sh", isDark ? "1" : "0"]);
    }

    function syncPortalScheme() {
        var scheme = PortalSettings.colorScheme;
        if (scheme === 2 && root.darkMode && root.appearanceMode !== "dark") {
            Settings.patch("bar", { darkMode: false });
            root.syncDesktopTheme(false);
            return true;
        }
        if (scheme === 1 && !root.darkMode && root.appearanceMode !== "light") {
            Settings.patch("bar", { darkMode: true });
            root.syncDesktopTheme(true);
            return true;
        }
        return false;
    }

    function syncInitial() {
        if (_syncedOnce || !Settings.ready) return;
        _syncedOnce = true;
        if (appearanceMode === "auto") {
            var autoDark = autoIsDark();
            if (autoDark !== darkMode) {
                setAppearance("auto");
                return;
            }
        }
        if (!syncPortalScheme()) syncDesktopTheme(darkMode);
    }

    Timer {
        interval: 60000
        repeat: true
        triggeredOnStart: true
        running: root.appearanceMode === "auto"
        onTriggered: {
            if (!Settings.ready) return;
            var d = root.autoIsDark();
            if (d !== root.darkMode) root.setAppearance("auto");
        }
    }

    Connections {
        target: PortalSettings
        function onColorSchemeChanged() { root.syncPortalScheme(); }
    }

    Connections {
        target: Settings
        function onReadyChanged() { root.syncInitial(); }
    }

    Component.onCompleted: root.syncInitial()
}
