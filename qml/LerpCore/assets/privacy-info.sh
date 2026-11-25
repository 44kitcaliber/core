#!/bin/sh
# Portal permissions, LUKS, firewall, and Secure Boot facts (key=value, no root).

portal_avail=0
if command -v flatpak >/dev/null 2>&1; then
    out=$(timeout 4 flatpak permissions 2>/dev/null || true)
    if [ -n "$out" ]; then
        portal_avail=1
        printf '%s\n' "$out" | awk -F'\t' '
            NF >= 4 {
                tbl = $1; pid = $2; app = $3; perms = $4
                gsub(/^[ \t]+|[ \t]+$/, "", tbl)
                gsub(/^[ \t]+|[ \t]+$/, "", pid)
                gsub(/^[ \t]+|[ \t]+$/, "", app)
                gsub(/^[ \t]+|[ \t]+$/, "", perms)
                if (tbl == "Table" || app == "") next
                cat = ""
                if (tbl == "location") cat = "location"
                else if (tbl == "devices" && pid == "camera") cat = "camera"
                else if (tbl == "devices" && (pid == "microphone" || pid == "audio")) cat = "microphone"
                else if (tbl == "screencast") cat = "screencast"
                else if (tbl == "documents") cat = "files"
                else if (tbl == "background") cat = "background"
                else if (tbl == "notifications") cat = "notifications"
                if (cat != "") printf "perm=%s\t%s\t%s\t%s\t%s\n", cat, tbl, pid, app, perms
            }'
    fi
fi

luks_devs=""
if command -v lsblk >/dev/null 2>&1; then
    luks_devs=$(lsblk -nrpo NAME,FSTYPE 2>/dev/null | awk '$2 == "crypto_LUKS" { print $1 }' | paste -sd ',' -)
fi
luks=0
[ -n "$luks_devs" ] && luks=1

fw_backend="none"
fw_active=0
if command -v firewall-cmd >/dev/null 2>&1; then
    fw_backend="firewalld"
    systemctl is-active --quiet firewalld 2>/dev/null && fw_active=1
elif command -v ufw >/dev/null 2>&1; then
    fw_backend="ufw"
    if systemctl is-active --quiet ufw 2>/dev/null && [ -r /etc/ufw/ufw.conf ] && grep -qi '^ENABLED=yes' /etc/ufw/ufw.conf 2>/dev/null; then
        fw_active=1
    fi
elif command -v nft >/dev/null 2>&1 && systemctl is-active --quiet nftables 2>/dev/null; then
    fw_backend="nftables"
    fw_active=1
fi

sb_state="unknown"
sb_var=""
for f in /sys/firmware/efi/efivars/SecureBoot-*; do
    [ -r "$f" ] && { sb_var="$f"; break; }
done
if [ -n "$sb_var" ]; then
    # Byte 4 follows the 4-byte EFI variable attribute header.
    case "$(od -An -t u1 -j4 -N1 "$sb_var" 2>/dev/null | tr -d ' \n')" in
        1) sb_state="enabled" ;;
        0) sb_state="disabled" ;;
    esac
elif command -v mokutil >/dev/null 2>&1; then
    case "$(mokutil --sb-state 2>/dev/null || true)" in
        *enabled*) sb_state="enabled" ;;
        *disabled*) sb_state="disabled" ;;
    esac
elif command -v bootctl >/dev/null 2>&1; then
    case "$(bootctl status 2>/dev/null | grep -i 'Secure Boot:' | head -n 1 || true)" in
        *enabled*) sb_state="enabled" ;;
        *disabled*) sb_state="disabled" ;;
    esac
fi

printf 'portal_avail=%s\nluks=%s\nluks_devs=%s\nfw_backend=%s\nfw_active=%s\nsb_state=%s\n' \
    "$portal_avail" "$luks" "$luks_devs" "$fw_backend" "$fw_active" "$sb_state"
exit 0
