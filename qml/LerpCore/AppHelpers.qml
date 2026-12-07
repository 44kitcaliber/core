pragma Singleton

import QtQuick
import Quickshell
import Quickshell.Io

// Stateless helpers for apps, desktop entries, icons and key chords.
QtObject {
    readonly property string logoPath: Paths.asset("lerp-logo.svg")
    readonly property string repoBin: Paths.fromFileUrl(Qt.resolvedUrl("../../bin")).replace(/\/$/, "")
    readonly property string soundDir: Paths.data("sounds/lerp")
    property var soundLast: ({})
    // bar.uiSoundStyle "macos": the owner's own macOS sound files, named as in
    // WacOS's sons/mac folder. Apple's sounds are not redistributable, so none
    // ship with Lerp; a missing file falls back to the Lerp sound.
    readonly property string macSoundDir: Paths.data("sounds/macos")
    readonly property var macSounds: ({
        glass: "notificacao", shutter: "Screen_Capture", tink: "Tink",
        pop: "Pop", trash: "move_to_trash", charge: "PowerChime"
    })

    function sh(cmd) {
        Quickshell.execDetached(["sh", "-c", cmd]);
    }

    // The one way to show a folder in the user's default (inode/directory) file manager.
    // "" opens $HOME; "trash:///" opens the Trash (as trash:/// or its files folder,
    // whichever the file manager takes).
    function openInFileManager(path) {
        Quickshell.execDetached(["sh", Paths.asset("open-folder.sh"), path ? String(path) : ""]);
    }

    // macName picks the macOS file when one Lerp sound covers several macOS ones (trash: move vs empty).
    // Files that stand in when a WacOS name is missing (most Mac sound sets lack notificacao).
    readonly property var macFallbacks: ({ notificacao: "Glass" })

    function playSound(name, vol, macName) {
        if (Settings.bar && Settings.bar.uiSounds === false) return;
        var now = Date.now();
        var last = soundLast[name] || 0;
        if (now - last < 90) return;
        soundLast[name] = now;
        var volume = "--volume=" + (vol === undefined ? 0.8 : vol);
        var lerpFile = soundDir + "/" + name + ".wav";
        var mac = Settings.bar && Settings.bar.uiSoundStyle === "macos" ? (macName || macSounds[name] || "") : "";
        if (mac === "") {
            Quickshell.execDetached(["pw-play", volume, lerpFile]);
            return;
        }
        var alt = macFallbacks[mac] ? macSoundDir + "/" + macFallbacks[mac] + ".wav" : "";
        Quickshell.execDetached(["sh", "-c",
            'f="$1"; [ -f "$f" ] || f="$4"; [ -n "$f" ] && [ -f "$f" ] || f="$2"; exec pw-play "$3" "$f"',
            "sh", macSoundDir + "/" + mac + ".wav", lerpFile, volume, alt]);
    }

    function toolCommand(name, args) {
        var finder = 'tool="$1"; repo="$2"; bin="$3"; shift 3; '
            + 'for candidate in "${LERP_BIN:-/nonexistent}/$tool" "$repo/$tool" "$bin" '
            + '"/usr/bin/$tool" "/usr/local/bin/$tool"; do '
            + 'if [ -x "$candidate" ]; then exec "$candidate" "$@"; fi; done; '
            + 'exec "$tool" "$@"';
        return ["sh", "-c", finder, "sh", name, repoBin, Paths.bin(name)].concat(args || []);
    }

    function runTool(name, args) {
        Quickshell.execDetached(toolCommand(name, args));
    }

    function lookup(appId) {
        if (!appId)
            return null;
        var entry = DesktopEntries.byId(appId);
        if (!entry && DesktopEntries.heuristicLookup)
            entry = DesktopEntries.heuristicLookup(appId);
        return entry;
    }

    function iconSrc(name, logicalPx) {
        var n = String(name || "");
        var px = logicalPx > 0 ? logicalPx : 20;
        var p = Icons.appSrc(n, px);
        if (p !== "") return p;
        return Icons.src("application-x-executable", px);
    }

    // Kinds are checked in this order; a token matches when it is part of the app id.
    readonly property var appKindTokens: [
        { kind: "terminal", tokens: ["kitty", "alacritty", "foot", "wezterm", "ghostty",
                                     "konsole", "terminal", "xterm", "urxvt", "terminator",
                                     "tilix", "ptyxis"] },
        { kind: "browser", tokens: ["firefox", "chromium", "chrome", "brave", "zen-browser",
                                    "zen_browser", "vivaldi", "librewolf", "floorp", "waterfox",
                                    "opera", "epiphany", "falkon", "helium", "thorium",
                                    "microsoft-edge", "qutebrowser"] },
        { kind: "files", tokens: ["nautilus", "dolphin", "thunar", "nemo", "pcmanfm", "caja",
                                  "krusader"] },
        { kind: "editor", tokens: ["code", "codium", "cursor", "dev.zed", "kate", "gedit",
                                  "sublime", "geany", "neovide", "emacs", "jetbrains",
                                  "pycharm", "intellij", "clion", "webstorm"] }
    ]

    function appKind(id) {
        if (!id)
            return "";
        var value = id.toLowerCase();
        // Only the exact id is the browser; a substring test would also match "zenity".
        if (value === "zen")
            return "browser";
        for (var i = 0; i < appKindTokens.length; i++) {
            var tokens = appKindTokens[i].tokens;
            for (var t = 0; t < tokens.length; t++) {
                if (value.indexOf(tokens[t]) !== -1)
                    return appKindTokens[i].kind;
            }
        }
        return "";
    }

    // The modifier name wtype expects for a key name given in lower case.
    function wtypeModifier(name) {
        if (name === "ctrl" || name === "control")
            return "ctrl";
        if (name === "super" || name === "win" || name === "cmd")
            return "logo";
        return name;
    }

    function keysCommand(mods, k, targetAddr) {
        var wtypeMods = [];
        var hyprMods = [];
        for (var i = 0; i < mods.length; i++) {
            var original = String(mods[i]);
            wtypeMods.push(wtypeModifier(original.toLowerCase()));
            hyprMods.push(original.toUpperCase());
        }

        var wtypeCommand = "wtype";
        for (i = 0; i < wtypeMods.length; i++)
            wtypeCommand += " -M " + wtypeMods[i];
        wtypeCommand += " -k " + k;
        for (i = wtypeMods.length - 1; i >= 0; i--)
            wtypeCommand += " -m " + wtypeMods[i];

        var ydotoolKey = mods.length > 0 ? mods.join("+") + "+" + k : String(k);

        var hyprJoined = hyprMods.join(" ");
        var prefix = hyprJoined ? hyprJoined + ", " : "";
        var targeted = targetAddr !== "";
        var sendArg = prefix + k + ", " + (targeted ? "address:" + targetAddr : "activewindow");
        var activeArg = prefix + k + ", activewindow";
        var focus = targeted
            ? "hyprctl dispatch focuswindow address:" + targetAddr + " >/dev/null 2>&1; sleep 0.04; "
            : "sleep 0.03; ";

        // Without wtype or ydotool, hyprctl sends the chord to the target, then to the active window.
        var script = focus
            + "if command -v wtype >/dev/null 2>&1; then " + wtypeCommand
            + "; elif command -v ydotool >/dev/null 2>&1; then ydotool key " + ydotoolKey
            + "; else hyprctl dispatch sendshortcut \"" + sendArg
            + "\" 2>/dev/null || hyprctl dispatch sendshortcut \"" + activeArg
            + "\" 2>/dev/null || true; fi";
        return ["sh", "-c", script];
    }
}
