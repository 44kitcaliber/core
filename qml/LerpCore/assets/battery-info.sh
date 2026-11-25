#!/bin/sh
# Battery facts (key=value) followed by 10-day UPower history ("h=<epoch> <pct> <state>").
# UPower states: 1=charging 2=discharging 3=empty 4=full 5/6=pending.

bat=""
for d in /sys/class/power_supply/*; do
    [ -r "$d/type" ] || continue
    [ "$(cat "$d/type" 2>/dev/null)" = Battery ] || continue
    [ "$(cat "$d/scope" 2>/dev/null)" = Device ] && continue   # mice, headsets
    [ "$(cat "$d/present" 2>/dev/null || echo 1)" = 1 ] || continue
    bat=$d; break
done
[ -n "$bat" ] || { echo present=0; exit 0; }

ac=0
for d in /sys/class/power_supply/*; do
    [ -r "$d/type" ] || continue
    case "$(cat "$d/type" 2>/dev/null)" in
        Mains|USB*) [ "$(cat "$d/online" 2>/dev/null)" = 1 ] && ac=1 ;;
    esac
done

rd() { [ -r "$bat/$1" ] && tr -d '\n' < "$bat/$1" || true; }
name=${bat##*/}
cat <<EOF
present=1
ac=$ac
name=$name
percent=$(rd capacity)
status=$(rd status)
technology=$(rd technology)
cycles=$(rd cycle_count)
EOF

full=$(rd energy_full); design=$(rd energy_full_design)
[ -n "$full" ] || { full=$(rd charge_full); design=$(rd charge_full_design); }
if [ -n "$full" ] && [ -n "$design" ] && [ "$design" -gt 0 ] 2>/dev/null; then
    echo "health=$(( full * 100 / design ))"
fi
lp="$bat/charge_control_end_threshold"
if [ -r "$lp" ]; then
    printf 'limit=%s\nlimitpath=%s\n' "$(cat "$lp")" "$lp"
fi

dev=/org/freedesktop/UPower/devices/battery_$name
echo "device=$dev"
command -v gdbus >/dev/null 2>&1 || exit 0
timeout 5 gdbus call --system --dest org.freedesktop.UPower --object-path "$dev" \
    --method org.freedesktop.UPower.Device.GetHistory charge 864000 4000 2>/dev/null \
  | grep -oE '\((uint32 )?[0-9]+, [0-9.]+, (uint32 )?[0-9]+\)' \
  | tr -d '(),' | sed 's/uint32 //g' \
  | awk '{ printf "%s %s %s\n", $1, $2, $3 }' | sort -n | sed 's/^/h=/'
