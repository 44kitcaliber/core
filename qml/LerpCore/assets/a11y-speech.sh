#!/bin/sh
# Screen reader (Orca) and TTS (spd-say / espeak-ng) helper.
set -eu

HERE=$(CDPATH='' cd -- "$(dirname -- "$0")" && pwd)
. "$HERE/_common.sh"

STATE_DIR="${XDG_STATE_HOME:-$HOME/.local/state}/lerp"
STATE_FILE="$STATE_DIR/a11y-speech.env"

cmd_status() {
    has_orca=0; orca_running=0; has_spd=0; has_espeak=0; screen_reader=0

    command -v orca >/dev/null 2>&1 && has_orca=1
    if [ "$has_orca" = "1" ] && pgrep -x orca >/dev/null 2>&1; then
        orca_running=1
    fi
    command -v spd-say >/dev/null 2>&1 && has_spd=1
    command -v espeak-ng >/dev/null 2>&1 && has_espeak=1

    if gs_ok org.gnome.desktop.a11y.applications screen-reader-enabled; then
        sr=$(timeout 2 gsettings get org.gnome.desktop.a11y.applications screen-reader-enabled 2>/dev/null || true)
        [ "$sr" = "true" ] && screen_reader=1
    fi
    [ "$orca_running" = "1" ] && screen_reader=1

    engine=""
    voices=""
    if [ "$has_spd" = "1" ]; then
        engine="speech-dispatcher (spd-say)"
        voices=$(timeout 2 spd-say -L 2>/dev/null | awk 'NR > 1 && NF > 0 { print $1 }' | head -n 12 | paste -sd, - || true)
    elif [ "$has_espeak" = "1" ]; then
        engine="espeak-ng"
        voices=$(timeout 2 espeak-ng --voices=en 2>/dev/null | awk 'NR > 1 && NF >= 4 { print $4 }' | head -n 12 | paste -sd, - || true)
    fi

    cat <<EOF
has_orca=$has_orca
orca_running=$orca_running
screen_reader=$screen_reader
has_spd=$has_spd
has_espeak=$has_espeak
engine=$engine
voices=${voices:-default}
speak_selection=$(state_get speak_selection 0)
rate=$(state_get rate 175)
voice=$(state_get voice default)
EOF
}

cmd_orca() {
    on=${1:-0}
    if gs_ok org.gnome.desktop.a11y.applications screen-reader-enabled; then
        [ "$on" = "1" ] && b=true || b=false
        timeout 2 gsettings set org.gnome.desktop.a11y.applications screen-reader-enabled "$b" >/dev/null 2>&1 || true
    fi
    if command -v orca >/dev/null 2>&1; then
        if [ "$on" = "1" ]; then
            pgrep -x orca >/dev/null 2>&1 || nohup orca >/dev/null 2>&1 &
        else
            pkill -x orca >/dev/null 2>&1 || true
        fi
    else
        [ "$on" = "1" ] && exit 1
    fi
}

cmd_save() {
    case "${1:-}" in
        speak_selection|rate|voice) state_set "$1" "${2:-}" ;;
        *) exit 2 ;;
    esac
}

cmd_speak() {
    rate=$(state_get rate 175)
    voice=$(state_get voice default)
    if [ "${1:-sample}" = "selection" ]; then
        text=""
        if command -v wl-paste >/dev/null 2>&1; then
            text=$(timeout 2 wl-paste --primary --no-newline 2>/dev/null || timeout 2 wl-paste --no-newline 2>/dev/null || true)
        fi
        if [ -z "$text" ]; then
            printf 'No text is currently selected.\n' >&2
            exit 1
        fi
    else
        text="Lerp Read and Speak voice preview."
    fi

    if command -v spd-say >/dev/null 2>&1; then
        spd_rate=$(awk -v r="$rate" 'BEGIN { v = int((r - 175) * 100 / 145); if (v < -100) v = -100; if (v > 100) v = 100; printf "%d", v }')
        set -- -r "$spd_rate"
        if [ "$voice" != "default" ] && [ -n "$voice" ]; then set -- "$@" -y "$voice"; fi
        spd-say "$@" -- "$text" >/dev/null 2>&1 &
    elif command -v espeak-ng >/dev/null 2>&1; then
        set -- -s "$rate"
        if [ "$voice" != "default" ] && [ -n "$voice" ]; then set -- "$@" -v "$voice"; fi
        espeak-ng "$@" -- "$text" >/dev/null 2>&1 &
    else
        printf 'Install speech-dispatcher (spd-say) or espeak-ng to speak text.\n' >&2
        exit 1
    fi
}

case "${1:-status}" in
    status) cmd_status ;;
    orca) shift; cmd_orca "${1:-0}" ;;
    save) shift; cmd_save "${1:-}" "${2:-}" ;;
    speak) shift; cmd_speak "${1:-sample}" ;;
    *) exit 2 ;;
esac
