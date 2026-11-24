#!/bin/sh
# Mono audio remap (pactl) and visual bell helper.
set -eu

HERE=$(CDPATH='' cd -- "$(dirname -- "$0")" && pwd)
. "$HERE/_common.sh"

SINK_NAME="lerp_a11y_mono"
STATE_DIR="${XDG_STATE_HOME:-$HOME/.local/state}/lerp"
PREV_FILE="$STATE_DIR/a11y-audio-prev-sink"

audio_ok() {
    command -v pactl >/dev/null 2>&1 || return 1
    timeout 2 pactl info >/dev/null 2>&1
}

mono_module_ids() {
    timeout 2 pactl list short modules 2>/dev/null \
        | awk -v s="sink_name=$SINK_NAME" '$2 == "module-remap-sink" && index($0, s) > 0 { print $1 }' || true
}

cmd_status() {
    if audio_ok; then
        def=$(timeout 2 pactl get-default-sink 2>/dev/null || true)
        mono=0
        if [ "$def" = "$SINK_NAME" ] || [ -n "$(mono_module_ids)" ]; then
            mono=1
        fi
        printf 'audio=1\nmono=%s\ndefault_sink=%s\n' "$mono" "$def"
    else
        printf 'audio=0\nmono=0\ndefault_sink=\n'
    fi

    if gs_ok org.gnome.desktop.wm.preferences visual-bell; then
        vb=$(timeout 2 gsettings get org.gnome.desktop.wm.preferences visual-bell 2>/dev/null || true)
        [ "$vb" = "true" ] && vb=1 || vb=0
        printf 'gsettings=1\nvisual_bell=%s\n' "$vb"
    else
        printf 'gsettings=0\nvisual_bell=0\n'
    fi
}

cmd_mono() {
    on=${1:-0}
    audio_ok || { printf 'PipeWire / PulseAudio (pactl) is unavailable.\n' >&2; exit 1; }
    if [ "$on" = "1" ]; then
        if [ -n "$(mono_module_ids)" ]; then
            timeout 2 pactl set-default-sink "$SINK_NAME" >/dev/null 2>&1 || true
            exit 0
        fi
        master=$(timeout 2 pactl get-default-sink 2>/dev/null || true)
        if [ -z "$master" ] || [ "$master" = "$SINK_NAME" ]; then
            master=$(timeout 2 pactl list short sinks 2>/dev/null | awk -v s="$SINK_NAME" '$2 != s { print $2; exit }' || true)
        fi
        if [ -z "$master" ]; then
            printf 'No output device found to remap to mono.\n' >&2
            exit 1
        fi
        mkdir -p "$STATE_DIR"
        printf '%s\n' "$master" > "$PREV_FILE"
        timeout 3 pactl load-module module-remap-sink \
            "sink_name=$SINK_NAME" \
            "master=$master" \
            "channels=2" \
            "channel_map=mono,mono" \
            "sink_properties=device.description=Mono_Audio" >/dev/null 2>&1
        timeout 2 pactl set-default-sink "$SINK_NAME" >/dev/null 2>&1 || true
    else
        for id in $(mono_module_ids); do
            timeout 2 pactl unload-module "$id" >/dev/null 2>&1 || true
        done
        if [ -r "$PREV_FILE" ]; then
            prev=$(tr -d '\n' < "$PREV_FILE")
            if [ -n "$prev" ] && [ "$prev" != "$SINK_NAME" ]; then
                timeout 2 pactl set-default-sink "$prev" >/dev/null 2>&1 || true
            fi
        fi
    fi
}

cmd_flash() {
    on=${1:-0}
    gs_ok org.gnome.desktop.wm.preferences visual-bell || exit 1
    [ "$on" = "1" ] && b=true || b=false
    timeout 2 gsettings set org.gnome.desktop.wm.preferences visual-bell "$b" >/dev/null 2>&1
    timeout 2 gsettings set org.gnome.desktop.wm.preferences visual-bell-type "'fullscreen-flash'" >/dev/null 2>&1 || true
}

case "${1:-status}" in
    status) cmd_status ;;
    mono) shift; cmd_mono "${1:-0}" ;;
    flash) shift; cmd_flash "${1:-0}" ;;
    *) exit 2 ;;
esac
