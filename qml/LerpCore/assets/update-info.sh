#!/bin/sh
# System package, Flatpak, Lerp checkout, and timer update facts (key=value).

[ -r /etc/os-release ] && . /etc/os-release || { [ -r /usr/lib/os-release ] && . /usr/lib/os-release; }
printf 'os=%s\nkernel=%s\n' "${PRETTY_NAME:-${NAME:-Linux}}" "$(uname -r)"

pkg_mgr="none"
pkg_out=""
if command -v checkupdates >/dev/null 2>&1; then
    pkg_mgr="pacman"
    pkg_out=$(timeout 15 checkupdates 2>/dev/null || true)
elif command -v pacman >/dev/null 2>&1; then
    pkg_mgr="pacman"
    pkg_out=$(timeout 10 pacman -Qu 2>/dev/null || true)
elif command -v dnf >/dev/null 2>&1; then
    pkg_mgr="dnf"
    pkg_out=$(timeout 15 dnf -q check-upgrade --refresh=0 2>/dev/null | awk 'NF >= 2 && $1 !~ /^(Last|Obsoleting|Security)/ { print $1, $2 }' || true)
elif command -v apt-get >/dev/null 2>&1; then
    pkg_mgr="apt"
    pkg_out=$(timeout 15 apt list --upgradable 2>/dev/null | awk -F'[ /]' 'NR > 1 && NF >= 2 { print $1, $3 }' || true)
elif command -v zypper >/dev/null 2>&1; then
    pkg_mgr="zypper"
    pkg_out=$(timeout 15 zypper --non-interactive list-updates 2>/dev/null | awk -F'|' 'NR > 4 && NF >= 5 { gsub(/ /, "", $3); gsub(/ /, "", $5); if ($3 != "") print $3, $5 }' || true)
fi

pkg_count=0
[ -n "$pkg_out" ] && pkg_count=$(printf '%s\n' "$pkg_out" | grep -c '[^[:space:]]' || true)
printf 'pkg_mgr=%s\npkg_count=%s\n' "$pkg_mgr" "$pkg_count"
if [ "$pkg_count" -gt 0 ]; then
    printf '%s\n' "$pkg_out" | awk 'NR <= 40 && NF { n = $1; sub(/^[^ ]+ /, ""); printf "pkg_item=%s|%s\n", n, $0 }'
fi

fp_count=0
if command -v flatpak >/dev/null 2>&1; then
    printf 'flatpak_available=1\n'
    fp_out=$(timeout 10 flatpak remote-ls --updates --columns=name,version 2>/dev/null || true)
    if [ -n "$fp_out" ]; then
        fp_count=$(printf '%s\n' "$fp_out" | grep -c '[^[:space:]]' || true)
        printf '%s\n' "$fp_out" | head -n 20 | while IFS=$(printf '\t') read -r fname fver; do
            [ -n "$fname" ] || continue
            printf 'flatpak_item=%s|%s\n' "$fname" "$fver"
        done
    fi
else
    printf 'flatpak_available=0\n'
fi
printf 'flatpak_count=%s\n' "$fp_count"

lerp_bin=$(command -v lerp-update 2>/dev/null || true)
if [ -z "$lerp_bin" ]; then
    cand="${XDG_BIN_HOME:-${HOME:-}/.local/bin}/lerp-update"
    [ -x "$cand" ] && lerp_bin="$cand"
fi
if [ -n "$lerp_bin" ]; then
    lerp_out=$(timeout 20 "$lerp_bin" --check 2>&1 || { [ $? -ne 124 ] || echo 'error: timed out'; })
    lerp_last=$(printf '%s\n' "$lerp_out" | tail -n 1)
    lerp_behind=0
    case "$lerp_out" in *behind*|*update*available*|*commit*behind*) lerp_behind=1 ;; esac
    printf 'lerp_available=1\nlerp_status=%s\nlerp_behind=%s\n' "$lerp_last" "$lerp_behind"
else
    printf 'lerp_available=0\nlerp_status=lerp-update helper not found\nlerp_behind=0\n'
fi

auto_unit=""; auto_enabled=0; systemd_ok=0
if command -v systemctl >/dev/null 2>&1 && systemctl is-system-running >/dev/null 2>&1; then
    systemd_ok=1
    for u in pacman-sync.timer pkgfile-update.timer pamac-cleancache.timer archlinux-keyring-wkd-sync.timer dnf5-automatic.timer dnf-makecache.timer apt-daily-upgrade.timer flatpak-update.timer unattended-upgrades.service; do
        case "$(systemctl is-enabled "$u" 2>/dev/null || true)" in
            enabled|enabled-runtime|static) auto_unit="$u"; auto_enabled=1; break ;;
            disabled) [ -n "$auto_unit" ] || auto_unit="$u" ;;
        esac
    done
fi
printf 'systemd_ok=%s\nauto_unit=%s\nauto_enabled=%s\n' "$systemd_ok" "$auto_unit" "$auto_enabled"
