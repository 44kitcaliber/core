pragma Singleton

import QtQuick
import Quickshell
import LerpFiles
import LerpSystem

Scope {
    id: root

    readonly property string appearanceMode: (Settings.bar && Settings.bar.appearanceMode) ? String(Settings.bar.appearanceMode) : "dark"
    readonly property bool darkMode: !(Settings.bar && Settings.bar.darkMode === false)
    readonly property string iconStyle: (Settings.appearance && Settings.appearance.iconStyle) ? String(Settings.appearance.iconStyle) : "default"
    // appearance.iconStyleSource: "lerp" uses the icon theme variants (and the tint shader);
    // "wacos" restyles the shell's icons with WacOS's pixel filters in the icon cache.
    readonly property string iconStyleSource: Settings.appearance && Settings.appearance.iconStyleSource === "wacos" ? "wacos" : "lerp"
    // appearance.iconStyleTone: Clear and Tinted come in Light and Dark, as in macOS 26;
    // "auto" follows the system appearance.
    readonly property string iconStyleTone: Settings.appearance && (Settings.appearance.iconStyleTone === "light" || Settings.appearance.iconStyleTone === "dark")
        ? String(Settings.appearance.iconStyleTone) : "auto"
    readonly property string accentColor: String((Settings.dock && Settings.dock.accent) || "#0A84FF")

    property bool _syncedOnce: false
    property bool _lastSyncedDark: true
    property string _lastSyncedIconStyle: ""

    onDarkModeChanged: {
        if (_syncedOnce && darkMode !== _lastSyncedDark)
            syncDesktopTheme(darkMode);
    }

    onIconStyleChanged: {
        if (_syncedOnce && iconStyle !== _lastSyncedIconStyle)
            syncDesktopTheme(darkMode);
    }

    onIconStyleSourceChanged: if (_syncedOnce) syncDesktopTheme(darkMode)
    onIconStyleToneChanged: if (_syncedOnce && (iconStyle === "clear" || iconStyle === "tinted")) syncDesktopTheme(darkMode)
    onAccentColorChanged: if (_syncedOnce && iconStyleSource === "wacos" && iconStyle === "tinted") syncDesktopTheme(darkMode)

    function autoIsDark() {
        var h = new Date().getHours();
        return h < 7 || h >= 19;
    }

    function setAppearance(mode) {
        if (["light", "dark", "auto"].indexOf(mode) < 0) return;
        var dark = mode === "auto" ? autoIsDark() : mode === "dark";
        Settings.patch("bar", { darkMode: dark, appearanceMode: mode });
        syncDesktopTheme(dark);
    }

    function syncDesktopTheme(isDark, skipClearSync) {
        _lastSyncedDark = isDark;
        _lastSyncedIconStyle = iconStyle;
        var toned = iconStyle === "clear" || iconStyle === "tinted";
        var iconDark = toned && iconStyleTone !== "auto" ? iconStyleTone === "dark" : isDark;
        var iconTheme = typeof IconCache.setThemeForStyle === "function"
            ? IconCache.setThemeForStyle(iconStyle, iconDark)
            : IconCache.setThemeForDark(isDark);
        if (iconTheme === "hicolor") iconTheme = "";
        var script = [
            'dark="$1"; icon_theme="$2"',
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
            '  [ -n "$icon_theme" ] && gsettings set org.gnome.desktop.interface icon-theme "$icon_theme" 2>/dev/null || true',
            'fi',
            'set_ini_key() {',
            '  ini="$1"; sec="$2"; key="$3"; val="$4"; tmp="$ini.tmp.$$"',
            '  mkdir -p "$(dirname "$ini")" || return 0',
            '  if [ -f "$ini" ]; then',
            '    awk -v sec="$sec" -v key="$key" -v val="$val" \'',
            '      BEGIN { in_s = 0; seen_s = 0; wrote = 0; hdr = "[" sec "]" }',
            '      $0 ~ "^\\\\[" sec "\\\\][ \\t\\r]*$" { in_s = 1; seen_s = 1; print; next }',
            '      /^\\[/ { if (in_s && !wrote) { print key "=" val; wrote = 1 } in_s = 0; print; next }',
            '      in_s && $0 ~ "^[ \\t]*" key "[ \\t]*=" { if (!wrote) { print key "=" val; wrote = 1 } next }',
            '      { print }',
            '      END { if (!seen_s) { print hdr; print key "=" val } else if (!wrote) { print key "=" val } }',
            '    \' "$ini" > "$tmp" && mv -f "$tmp" "$ini" || rm -f "$tmp"',
            '  else',
            '    printf \'[%s]\\n%s=%s\\n\' "$sec" "$key" "$val" > "$tmp" && mv -f "$tmp" "$ini" || rm -f "$tmp"',
            '  fi',
            '}',
            'for gtk in gtk-3.0 gtk-4.0; do',
            '  set_ini_key "$cfg/$gtk/settings.ini" Settings gtk-application-prefer-dark-theme "$dark"',
            '  [ -n "$icon_theme" ] && set_ini_key "$cfg/$gtk/settings.ini" Settings gtk-icon-theme-name "$icon_theme"',
            'done',
            'if [ -n "$icon_theme" ]; then',
            '  for qt in qt6ct qt5ct; do',
            '    [ -f "$cfg/$qt/$qt.conf" ] && set_ini_key "$cfg/$qt/$qt.conf" Appearance icon_theme "$icon_theme"',
            '  done',
            'fi'
        ].join("\n");
        Quickshell.execDetached(["sh", "-c", script, "sh", isDark ? "1" : "0", iconTheme]);
        // Apps keep the theme above; the shell's own icon cache switches to the WacOS-styled pseudo theme.
        if (iconStyleSource === "wacos" && typeof IconCache.setThemeForStyleSource === "function")
            IconCache.setThemeForStyleSource(iconStyle, iconDark, "wacos", accentColor);
        if (!skipClearSync && toned && typeof IconCache.ensureClearThemes === "function")
            IconCache.ensureClearThemes();
    }

    Connections {
        target: IconCache
        function onClearThemesSynced() {
            root.syncDesktopTheme(root.darkMode, true);
            if (typeof IconCache.refresh === "function")
                IconCache.refresh();
        }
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
