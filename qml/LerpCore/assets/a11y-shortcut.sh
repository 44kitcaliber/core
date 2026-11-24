#!/bin/sh
# Persists the accessibility shortcut checklist in $XDG_STATE_HOME/lerp/a11y-shortcuts.env.
set -eu

HERE=$(CDPATH='' cd -- "$(dirname -- "$0")" && pwd)
. "$HERE/_common.sh"

STATE_DIR="${XDG_STATE_HOME:-$HOME/.local/state}/lerp"
STATE_FILE="$STATE_DIR/a11y-shortcuts.env"
DEFAULT_ITEMS="screen-reader,zoom,invert,sticky-keys,slow-keys,mouse-keys,high-contrast,reduce-transparency,show-borders,reduce-motion,mono-audio"

case "${1:-status}" in
    status)
        if [ -r "$STATE_FILE" ] && grep -q '^items=' "$STATE_FILE" 2>/dev/null; then
            items=$(awk -F= '$1 == "items" { sub(/^[^=]*=/, ""); v=$0 } END { print v }' "$STATE_FILE")
        else
            items=$DEFAULT_ITEMS
        fi
        printf 'items=%s\nspeak=%s\n' "$items" "$(state_get speak 0)"
        ;;
    set-items) shift; state_set items "${1:-}" ;;
    set-speak) shift; [ "${1:-0}" = "1" ] && state_set speak 1 || state_set speak 0 ;;
    *) exit 2 ;;
esac
