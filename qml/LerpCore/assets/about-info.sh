#!/bin/sh
# Hardware and OS facts for AboutApp.qml (key=value, no root required).

dmi() { [ -r "/sys/class/dmi/id/$1" ] && tr -d '\n' < "/sys/class/dmi/id/$1" || true; }
junk() {
    case "$(printf %s "$1" | tr 'A-Z' 'a-z')" in
        ""|none|"not applicable"|"not specified"|unknown*|*"to be filled"*|*"o.e.m"*|*"system product"*|*"system version"*|*"default string"*|*"type1productconfigid"*|"n/a"|"-") return 0 ;;
    esac
    return 1
}
clean_vendor() {
    printf %s "$1" | sed -e 's/,\? *\(Inc\|INC\|Corporation\|CORPORATION\|Corp\|CO\.\?, *LTD\|Co\., *Ltd\|Computer\|COMPUTER\)\.\?//g' -e 's/  */ /g' -e 's/^ //; s/ $//'
}

[ -r /etc/os-release ] && . /etc/os-release || { [ -r /usr/lib/os-release ] && . /usr/lib/os-release; }

vendor=$(dmi sys_vendor); pname=$(dmi product_name); pver=$(dmi product_version)
bvendor=$(dmi board_vendor); bname=$(dmi board_name)
model=""
if ! junk "$pname"; then
    model="$pname"
    # Lenovo stores the marketing name in product_version and a model code in product_name.
    if ! junk "$pver" && printf %s "$vendor" | grep -qi lenovo; then model="$pver"; fi
elif ! junk "$bname"; then
    model="$(clean_vendor "$bvendor") $bname"
    junk "$bvendor" && model="$bname"
fi
vend=""; junk "$vendor" || vend=$(clean_vendor "$vendor")
[ -n "$vend" ] || { junk "$bvendor" || vend=$(clean_vendor "$bvendor"); }

kind="Computer"; kindkey="desktop"
case "$(dmi chassis_type)" in
    8|9|10|14|31|32) kind="Laptop"; kindkey="laptop" ;;
    30) kind="Tablet"; kindkey="tablet" ;;
    3|4|5|6|7|13|15|16|17|23|24|35|36) kind="Desktop"; kindkey="desktop" ;;
    11) kind="Handheld"; kindkey="tablet" ;;
esac
if [ "$kind" = Computer ] && ls /sys/class/power_supply/BAT* >/dev/null 2>&1; then
    kind="Laptop"; kindkey="laptop"
fi
case "$(systemd-detect-virt 2>/dev/null)" in ""|none) ;; *) kind="Virtual Machine" ;; esac

hname=""
[ -r /etc/hostname ] && hname=$(tr -d '\n' < /etc/hostname)
[ -n "$hname" ] || hname=$(uname -n 2>/dev/null)
serial=$(dmi product_serial)
junk "$serial" && serial=$(dmi board_serial)
junk "$serial" && serial=""

printf 'model=%s\nsub=%s\nkind=%s\nhostname=%s\nserial=%s\n' \
    "$model" "$kind${vend:+ · $vend}" "$kindkey" "$hname" "$serial"

cpu=$(awk -F: '/^model name/ {print $2; exit}' /proc/cpuinfo 2>/dev/null)
[ -n "$cpu" ] || cpu=$(lscpu 2>/dev/null | sed -n 's/^Model name: *//p' | head -n1)
[ -n "$cpu" ] || cpu=$(awk -F: '/^(Hardware|Processor|cpu model)/ {print $2; exit}' /proc/cpuinfo 2>/dev/null)
cpu=$(printf %s "$cpu" | sed -e 's/(R)//g; s/(TM)//g; s/ CPU / /; s/ CPU$//; s/ @ .*//; s/ with Radeon.*//; s/ w\/ .*//; s/  */ /g; s/^ //; s/ $//')
threads=$(nproc --all 2>/dev/null || grep -c '^processor' /proc/cpuinfo)
cores=$(lscpu -p=CORE,SOCKET 2>/dev/null | grep -v '^#' | sort -u | wc -l)
printf 'cpu=%s\n' "${cpu:-Unknown}"
if [ "${cores:-0}" -gt 0 ] 2>/dev/null && [ "${threads:-0}" -gt 0 ] 2>/dev/null; then
    if [ "$cores" = "$threads" ]; then printf 'cpusub=%s cores\n' "$cores"
    else printf 'cpusub=%s cores, %s threads\n' "$cores" "$threads"
    fi
fi

gpu=""
if command -v lspci >/dev/null 2>&1; then
    gpu=$(lspci -mm 2>/dev/null | awk -F'"' 'tolower($2) ~ /vga|3d|display/ {
        v=$4; d=$6
        if (match(d, /\[[^]]*\]/)) d=substr(d, RSTART+1, RLENGTH-2)
        if (v ~ /AMD|ATI|Advanced Micro/) v="AMD"; else if (v ~ /NVIDIA/) v="NVIDIA"; else if (v ~ /Intel/) v="Intel"
        sub(/ Corporation.*/, "", v)
        print v " " d }' | awk '!seen[$0]++' | head -n 3 | paste -sd'|' -)
fi
if [ -z "$gpu" ]; then
    for c in /sys/class/drm/card[0-9]; do
        [ -r "$c/device/vendor" ] || continue
        case "$(cat "$c/device/vendor")" in
            0x10de) n="NVIDIA Graphics" ;;
            0x1002) n="AMD Graphics" ;;
            0x8086) n="Intel Graphics" ;;
            *) n="" ;;
        esac
        [ -n "$n" ] && gpu="${gpu:+$gpu|}$n"
    done
fi
printf 'gpu=%s\n' "${gpu:-Unknown}"

# MemTotal excludes firmware-reserved RAM; round up to standard module sizes.
awk '/^MemTotal/ {
    g = $2 / 1048576
    n = split("1 2 3 4 6 8 12 16 24 32 48 64 96 128 192 256 384 512 768 1024", s, " ")
    r = int(g + 0.5)
    for (i = 1; i <= n; i++) if (s[i] >= g) { r = s[i]; break }
    printf "mem=%d GB\n", r }' /proc/meminfo

df -B1 --output=size,used,avail / 2>/dev/null | awk 'NR==2 {
    printf "disk=%s\ndiskused=%s\ndisksub=%s available\n", f($1), f($2), f($3) }
    function f(b) { return (b >= 1e12) ? sprintf("%.1f TB", b/1e12) : sprintf("%d GB", int(b/1e9 + 0.5)) }'

hyprver=""; qsver=""
command -v Hyprland >/dev/null 2>&1 && hyprver=$(Hyprland --version 2>/dev/null | head -n1 | sed -n 's/^Hyprland \([^ ]*\).*/\1/p')
command -v qs >/dev/null 2>&1 && qsver=$(qs --version 2>/dev/null | head -n1 | sed -n 's/^Quickshell \([^ ]*\).*/\1/p')
osname=$(printf %s "${NAME:-Linux}" | sed -e 's/ GNU\/Linux$//; s/ Linux$//')
osver="${VERSION:-${VERSION_ID:-}}"
if [ -z "$osver" ]; then
    case "${BUILD_ID:-}" in rolling|"") osver="Rolling Release" ;; *) osver="$BUILD_ID" ;; esac
fi

cat <<EOF
kernel=$(uname -r)
hyprland=$hyprver
quickshell=$qsver
osname=$osname
osver=$osver
pretty=${PRETTY_NAME:-Linux}
logo=${LOGO:-}
osid=${ID:-linux}
home=${HOME_URL:-https://www.kernel.org}
EOF

# User logo in assets/ overrides the distro logo.
d=$(cd "$(dirname "$0")" 2>/dev/null && pwd)
for f in linux-logo.svg linux-logo.png; do
    if [ -f "$d/$f" ]; then printf 'userlogo=%s\n' "$d/$f"; break; fi
done
