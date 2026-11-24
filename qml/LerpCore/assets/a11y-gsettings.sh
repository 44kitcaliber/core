#!/bin/sh
# GSettings and on-screen keyboard helper (key=value status).
set -eu

HERE=$(CDPATH='' cd -- "$(dirname -- "$0")" && pwd)
. "$HERE/_common.sh"

gs_get() {
    timeout 2 gsettings get "$1" "$2" 2>/dev/null | tr -d "'" || true
}

gs_bool() {
    [ "$(gs_get "$1" "$2")" = "true" ] && printf '1\n' || printf '0\n'
}

find_osk() {
    for b in wvkbd-mobintl wvkbd squeekboard onboard; do
        if command -v "$b" >/dev/null 2>&1; then
            printf '%s\n' "$b"
            return 0
        fi
    done
    printf '\n'
}

cmd_status() {
    osk_bin=$(find_osk)
    osk_running=0
    if [ -n "$osk_bin" ] && pgrep -x "$osk_bin" >/dev/null 2>&1; then
        osk_running=1
    fi

    if gs_ok; then
        cat <<EOF
gsettings=1
text_scale=$(gs_get org.gnome.desktop.interface text-scaling-factor)
cursor_size=$(gs_get org.gnome.desktop.interface cursor-size)
cursor_blink=$(gs_bool org.gnome.desktop.interface cursor-blink)
toolkit_a11y=$(gs_bool org.gnome.desktop.interface toolkit-accessibility)
show_status_shapes=$(gs_bool org.gnome.desktop.a11y.interface show-status-shapes)
reduced_motion=$(gs_bool org.gnome.desktop.a11y.interface reduced-motion)
high_contrast=$(gs_bool org.gnome.desktop.a11y.interface high-contrast)
screen_reader=$(gs_bool org.gnome.desktop.a11y.applications screen-reader-enabled)
screen_keyboard=$(gs_bool org.gnome.desktop.a11y.applications screen-keyboard-enabled)
sticky_keys=$(gs_bool org.gnome.desktop.a11y.keyboard stickykeys-enable)
sticky_two_key_off=$(gs_bool org.gnome.desktop.a11y.keyboard stickykeys-two-key-off)
sticky_beep=$(gs_bool org.gnome.desktop.a11y.keyboard stickykeys-modifier-beep)
slow_keys=$(gs_bool org.gnome.desktop.a11y.keyboard slowkeys-enable)
slow_delay=$(gs_get org.gnome.desktop.a11y.keyboard slowkeys-delay)
mouse_keys=$(gs_bool org.gnome.desktop.a11y.keyboard mousekeys-enable)
mouse_init_delay=$(gs_get org.gnome.desktop.a11y.keyboard mousekeys-init-delay)
mouse_max_speed=$(gs_get org.gnome.desktop.a11y.keyboard mousekeys-max-speed)
double_click=$(gs_get org.gnome.desktop.peripherals.mouse double-click)
tp_send_events=$(gs_get org.gnome.desktop.peripherals.touchpad send-events)
visual_bell=$(gs_bool org.gnome.desktop.wm.preferences visual-bell)
EOF
    else
        cat <<'EOF'
gsettings=0
text_scale=1.0
cursor_size=24
cursor_blink=1
toolkit_a11y=0
show_status_shapes=0
reduced_motion=0
high_contrast=0
screen_reader=0
screen_keyboard=0
sticky_keys=0
sticky_two_key_off=0
sticky_beep=0
slow_keys=0
slow_delay=300
mouse_keys=0
mouse_init_delay=300
mouse_max_speed=10
double_click=400
tp_send_events=enabled
visual_bell=0
EOF
    fi
    printf 'osk_bin=%s\nosk_running=%s\n' "$osk_bin" "$osk_running"
}

cmd_set() {
    schema=${1:-}; key=${2:-}; val=${3:-}
    gs_ok || exit 1
    case "$schema:$key" in
        org.gnome.desktop.interface:text-scaling-factor|\
        org.gnome.desktop.interface:cursor-size|\
        org.gnome.desktop.interface:cursor-blink|\
        org.gnome.desktop.interface:enable-animations|\
        org.gnome.desktop.interface:toolkit-accessibility|\
        org.gnome.desktop.a11y.interface:show-status-shapes|\
        org.gnome.desktop.a11y.interface:reduced-motion|\
        org.gnome.desktop.a11y.interface:high-contrast|\
        org.gnome.desktop.a11y.applications:screen-reader-enabled|\
        org.gnome.desktop.a11y.applications:screen-keyboard-enabled|\
        org.gnome.desktop.a11y.keyboard:enable|\
        org.gnome.desktop.a11y.keyboard:stickykeys-enable|\
        org.gnome.desktop.a11y.keyboard:stickykeys-two-key-off|\
        org.gnome.desktop.a11y.keyboard:stickykeys-modifier-beep|\
        org.gnome.desktop.a11y.keyboard:slowkeys-enable|\
        org.gnome.desktop.a11y.keyboard:slowkeys-delay|\
        org.gnome.desktop.a11y.keyboard:mousekeys-enable|\
        org.gnome.desktop.a11y.keyboard:mousekeys-init-delay|\
        org.gnome.desktop.a11y.keyboard:mousekeys-max-speed|\
        org.gnome.desktop.peripherals.mouse:double-click|\
        org.gnome.desktop.peripherals.touchpad:send-events|\
        org.gnome.desktop.wm.preferences:visual-bell|\
        org.gnome.desktop.wm.preferences:visual-bell-type)
            timeout 2 gsettings set "$schema" "$key" "$val" >/dev/null 2>&1
            ;;
        *) exit 2 ;;
    esac
}

cmd_osk() {
    on=${1:-0}
    osk_bin=$(find_osk)
    if gs_ok; then
        [ "$on" = "1" ] && b=true || b=false
        timeout 2 gsettings set org.gnome.desktop.a11y.applications screen-keyboard-enabled "$b" >/dev/null 2>&1 || true
    fi
    if [ -n "$osk_bin" ]; then
        if [ "$on" = "1" ]; then
            pgrep -x "$osk_bin" >/dev/null 2>&1 || nohup "$osk_bin" >/dev/null 2>&1 &
        else
            pkill -x "$osk_bin" >/dev/null 2>&1 || true
        fi
    fi
}

case "${1:-status}" in
    status) cmd_status ;;
    set) shift; cmd_set "${1:-}" "${2:-}" "${3:-}" ;;
    osk) shift; cmd_osk "${1:-0}" ;;
    *) exit 2 ;;
esac
