#!/bin/bash

dir="$1"
if [ -z "$dir" ] || [ ! -d "$dir" ]; then
    printf 'open-folder: not a directory: %s\n' "$dir" >&2
    exit 1
fi

data_dirs=("${XDG_DATA_HOME:-$HOME/.local/share}")
IFS=':' read -ra extra_dirs <<< "${XDG_DATA_DIRS:-/usr/local/share:/usr/share}"
for d in "${extra_dirs[@]}"; do
    [ -n "$d" ] && data_dirs+=("$d")
done

find_desktop_file() {
    local id="$1" d candidate
    for d in "${data_dirs[@]}"; do
        candidate="$d/applications/$id"
        if [ -f "$candidate" ]; then
            printf '%s\n' "$candidate"
            return 0
        fi
    done
    for d in "${data_dirs[@]}"; do
        candidate="$d/applications/${id//-//}"
        if [ -f "$candidate" ]; then
            printf '%s\n' "$candidate"
            return 0
        fi
    done
    return 1
}

is_non_terminal_desktop() {
    local file="$1" require_fm="${2:-0}"
    awk -v require_fm="$require_fm" '
        function trim(s) {
            gsub(/^[ \t]+|[ \t]+$/, "", s)
            return s
        }
        BEGIN {
            in_entry = 0
            is_term = 0
            has_fm = 0
            exec_line = ""
            split("kitty alacritty foot footclient wezterm wezterm-gui ghostty konsole xterm urxvt rxvt terminator tilix ptyxis gnome-terminal xfce4-terminal st ranger yazi nnn lf mc vifm", bl, " ")
            for (i in bl) blacklist[bl[i]] = 1
        }
        /^\[Desktop Entry\]/ { in_entry = 1; next }
        /^\[/ { if (in_entry) exit }
        in_entry {
            idx = index($0, "=")
            if (idx == 0) next
            key = trim(substr($0, 1, idx - 1))
            val = trim(substr($0, idx + 1))
            if (key == "Terminal") {
                if (tolower(val) == "true" || val == "1") is_term = 1
            } else if (key == "Categories") {
                n = split(val, cats, ";")
                for (i = 1; i <= n; i++) {
                    c = trim(cats[i])
                    if (c == "TerminalEmulator") is_term = 1
                    if (c == "FileManager") has_fm = 1
                }
            } else if (key == "Exec") {
                exec_line = val
            }
        }
        END {
            if (is_term) exit 1
            if (require_fm && !has_fm) exit 1
            if (exec_line != "") {
                n = split(exec_line, toks, /[ \t]+/)
                cmd = ""
                for (i = 1; i <= n; i++) {
                    t = toks[i]
                    gsub(/^["'\'']|["'\'']$/, "", t)
                    if (t == "" || t == "env") continue
                    if (t ~ /^[A-Za-z_][A-Za-z0-9_]*=/) continue
                    cmd = t
                    break
                }
                sub(/^.*\//, "", cmd)
                if (cmd in blacklist) exit 1
            }
            exit 0
        }
    ' "$file"
}

launch_desktop() {
    local desktop="$1" stem
    stem="$(basename "$desktop" .desktop)"
    if command -v gio >/dev/null 2>&1; then
        gio launch "$desktop" "$dir" >/dev/null 2>&1 && return 0
    fi
    if command -v gtk-launch >/dev/null 2>&1; then
        gtk-launch "$stem" "$dir" >/dev/null 2>&1 && return 0
    fi
    return 1
}

if command -v xdg-mime >/dev/null 2>&1; then
    default_id="$(xdg-mime query default inode/directory 2>/dev/null)"
    if [ -n "$default_id" ]; then
        if desktop_path="$(find_desktop_file "$default_id")" && is_non_terminal_desktop "$desktop_path" 0; then
            if launch_desktop "$desktop_path"; then
                exit 0
            fi
        fi
    fi
fi

for d in "${data_dirs[@]}"; do
    cache="$d/applications/mimeinfo.cache"
    [ -f "$cache" ] || continue
    line="$(grep -m1 '^inode/directory=' "$cache" 2>/dev/null)"
    [ -n "$line" ] || continue
    handlers="${line#inode/directory=}"
    IFS=';' read -ra ids <<< "$handlers"
    for id in "${ids[@]}"; do
        [ -n "$id" ] || continue
        if desktop_path="$(find_desktop_file "$id")" && is_non_terminal_desktop "$desktop_path" 1; then
            if launch_desktop "$desktop_path"; then
                exit 0
            fi
        fi
    done
done

for fm in arke dolphin nautilus thunar nemo pcmanfm-qt pcmanfm caja spacefm; do
    if command -v "$fm" >/dev/null 2>&1; then
        setsid -f "$fm" "$dir" >/dev/null 2>&1 </dev/null && exit 0
    fi
done

if command -v xdg-open >/dev/null 2>&1; then
    exec xdg-open "$dir"
fi

printf 'open-folder: no graphical file manager found for: %s\n' "$dir" >&2
exit 1
