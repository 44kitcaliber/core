#!/bin/sh
# Audio player, default-sink balance, and alert sound catalog (key=value).

player="none"
for p in pw-play paplay canberra-gtk-play; do
    if command -v "$p" >/dev/null 2>&1; then player="$p"; break; fi
done
echo "player=$player"

if command -v pactl >/dev/null 2>&1; then
    echo "pactl=1"
    bal=$(timeout 3 pactl get-sink-volume @DEFAULT_SINK@ 2>/dev/null | awk '
        /front-left:/ && /front-right:/ {
            l = -1; r = -1
            for (i = 1; i <= NF; i++) {
                if ($i == "front-left:" && (i + 3) <= NF) { v = $(i + 3); gsub(/[^0-9]/, "", v); l = v + 0 }
                if ($i == "front-right:" && (i + 3) <= NF) { v = $(i + 3); gsub(/[^0-9]/, "", v); r = v + 0 }
            }
            if (l >= 0 && r >= 0 && (l + r) > 0) {
                m = (l > r ? l : r)
                printf "%.3f\n", (m > 0 ? (r - l) / m : 0)
                exit
            }
        }')
    echo "balance=${bal:-0}"
else
    printf 'pactl=0\nbalance=0\n'
fi

label_for() {
    printf '%s' "$1" | sed 's/\.[^.]*$//' | tr '_-' '  ' | awk '{
        for (i = 1; i <= NF; i++) $i = toupper(substr($i, 1, 1)) substr($i, 2)
        print
    }'
}

data_home="${XDG_DATA_HOME:-$HOME/.local/share}"
seen=""

add_dir() {
    [ -d "$1" ] || return 0
    for f in "$1"/*.wav "$1"/*.oga "$1"/*.ogg; do
        [ -f "$f" ] || continue
        base=${f##*/}
        case "$base" in
            audio-channel-*|audio-test-*|service-*|network-*|power-*|suspend-*|screen-*|window-*|phone-*|trash-*) continue ;;
        esac
        lbl=$(label_for "$base")
        case "$seen" in *"|$lbl|"*) continue ;; esac
        seen="$seen|$lbl|"
        printf 'sound=%s\t%s\n' "$lbl" "$f"
    done
}

# $1 = bar.uiSoundStyle. With "macos", the owner's own macOS alert sounds come first, so
# their Glass/Pop/Tink win over Lerp's same-named ones. Only the classic alert names are
# listed; the folder's event sounds (Screen_Capture, move_to_trash, ...) are not alerts.
if [ "${1:-}" = "macos" ] && [ -d "$data_home/sounds/macos" ]; then
    for n in Basso Blow Bottle Frog Funk Glass Hero Morse Ping Pop Purr Sosumi Submarine Tink; do
        f="$data_home/sounds/macos/$n.wav"
        [ -f "$f" ] || continue
        seen="$seen|$n|"
        printf 'sound=%s\t%s\n' "$n" "$f"
    done
fi
add_dir "$data_home/sounds/lerp"
add_dir "/usr/share/sounds/freedesktop/stereo"
exit 0
