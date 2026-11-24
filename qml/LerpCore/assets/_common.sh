#!/bin/sh
# Shared helpers for LerpCore asset scripts (sourced, not executed directly).

state_get() {
    if [ -r "$STATE_FILE" ]; then
        val=$(awk -F= -v k="$1" '$1 == k { sub(/^[^=]*=/, ""); print; found=1 } END { if (!found) exit 1 }' "$STATE_FILE" 2>/dev/null || true)
        if [ -n "$val" ]; then
            printf '%s\n' "$val"
            return 0
        fi
    fi
    printf '%s\n' "$2"
}

state_set() {
    mkdir -p "$STATE_DIR"
    tmp="$STATE_FILE.tmp.$$"
    if [ -r "$STATE_FILE" ]; then
        awk -F= -v k="$1" '$1 != k { print }' "$STATE_FILE" > "$tmp" 2>/dev/null || : > "$tmp"
    else
        : > "$tmp"
    fi
    printf '%s=%s\n' "$1" "$2" >> "$tmp"
    mv -f "$tmp" "$STATE_FILE"
}

gs_ok() {
    command -v gsettings >/dev/null 2>&1 || return 1
    timeout 2 gsettings get "${1:-org.gnome.desktop.interface}" "${2:-cursor-blink}" >/dev/null 2>&1
}

json_escape() {
    printf '%s' "$1" | sed -e 's/\\/\\\\/g' -e 's/"/\\"/g' | tr -d '\r\n'
}
