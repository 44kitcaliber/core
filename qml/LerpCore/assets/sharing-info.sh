#!/bin/sh
# Hostname, LAN IP, and SSH/Samba/mDNS service facts (key=value, no root).

systemd_ok=0
if command -v systemctl >/dev/null 2>&1 && systemctl is-system-running >/dev/null 2>&1; then
    systemd_ok=1
fi

static_host=""; pretty_host=""
if [ "$systemd_ok" = 1 ] && command -v hostnamectl >/dev/null 2>&1; then
    static_host=$(hostnamectl --static 2>/dev/null | tr -d '\n')
    pretty_host=$(hostnamectl --pretty 2>/dev/null | tr -d '\n')
fi
[ -n "$static_host" ] || { [ -r /etc/hostname ] && static_host=$(tr -d '\n' < /etc/hostname); }
[ -n "$static_host" ] || static_host=$(uname -n 2>/dev/null | tr -d '\n')
[ -n "$pretty_host" ] || pretty_host="$static_host"

ip=""
if command -v ip >/dev/null 2>&1; then
    ip=$(ip -4 route get 1.1.1.1 2>/dev/null | awk '{for(i=1;i<=NF;i++) if($i=="src"){print $(i+1); exit}}')
    [ -n "$ip" ] || ip=$(ip -4 -o addr show scope global 2>/dev/null | awk 'NR==1 { split($4, a, "/"); print a[1] }')
fi

printf 'systemd_ok=%s\npretty=%s\nhostname=%s\nuser=%s\nip=%s\n' \
    "$systemd_ok" "$pretty_host" "$static_host" "${USER:-$(id -un 2>/dev/null)}" "$ip"

check_service() {
    prefix="$1"; shift
    found=""
    for u in "$@"; do
        if [ "$systemd_ok" = 1 ]; then
            if [ "$(systemctl show -p LoadState --value "$u" 2>/dev/null || true)" = "loaded" ]; then
                found="$u"; break
            fi
        elif [ -f "/usr/lib/systemd/system/$u" ] || [ -f "/etc/systemd/system/$u" ] || [ -f "/lib/systemd/system/$u" ]; then
            found="$u"; break
        fi
    done
    if [ -z "$found" ]; then
        printf '%s_installed=0\n%s_active=0\n%s_enabled=0\n%s_unit=\n' "$prefix" "$prefix" "$prefix" "$prefix"
        return
    fi
    act=0; en=0
    if [ "$systemd_ok" = 1 ]; then
        systemctl is-active --quiet "$found" 2>/dev/null && act=1
        systemctl is-enabled --quiet "$found" 2>/dev/null && en=1
    fi
    printf '%s_installed=1\n%s_active=%s\n%s_enabled=%s\n%s_unit=%s\n' \
        "$prefix" "$prefix" "$act" "$prefix" "$en" "$prefix" "$found"
}

check_service ssh sshd.service ssh.service
check_service smb smb.service smbd.service
check_service mdns avahi-daemon.service
