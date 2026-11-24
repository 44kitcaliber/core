#!/bin/sh
# Firewall status and control (ufw / firewalld); writes escalate via pkexec.
set -eu

cmd=${1:-status}

detect_backend() {
    has_ufw=0; has_fwd=0
    command -v ufw >/dev/null 2>&1 && has_ufw=1
    command -v firewall-cmd >/dev/null 2>&1 && has_fwd=1
    if [ "$has_fwd" -eq 1 ] && { [ "$has_ufw" -eq 0 ] || systemctl is-active --quiet firewalld 2>/dev/null; }; then
        echo firewalld
    elif [ "$has_ufw" -eq 1 ]; then
        echo ufw
    else
        echo none
    fi
}

status_ufw() {
    active=0
    if [ -r /etc/ufw/ufw.conf ]; then
        grep -Eq '^[[:space:]]*ENABLED[[:space:]]*=[[:space:]]*yes' /etc/ufw/ufw.conf 2>/dev/null && active=1
    elif systemctl is-active --quiet ufw 2>/dev/null; then
        active=1
    fi

    logging="off"
    if [ -r /etc/ufw/ufw.conf ]; then
        lv=$(sed -n 's/^[[:space:]]*LOGLEVEL[[:space:]]*=[[:space:]]*//p' /etc/ufw/ufw.conf 2>/dev/null | head -n 1 | tr -d '"\r ')
        [ -n "$lv" ] && logging="$lv"
    fi

    block_all=1
    if [ -r /etc/default/ufw ]; then
        pol=$(sed -n 's/^[[:space:]]*DEFAULT_INPUT_POLICY[[:space:]]*=[[:space:]]*//p' /etc/default/ufw 2>/dev/null | head -n 1 | tr -d '"\r ')
        case "$pol" in
            ACCEPT|accept) block_all=0 ;;
            DROP|REJECT|drop|reject) block_all=1 ;;
        esac
    fi

    stealth=0
    if [ -r /etc/ufw/before.rules ] && grep -Eq '^-A[[:space:]]+ufw-before-input[[:space:]]+-p[[:space:]]+icmp[[:space:]]+--icmp-type[[:space:]]+echo-request[[:space:]]+-j[[:space:]]+DROP' /etc/ufw/before.rules 2>/dev/null; then
        stealth=1
    fi

    printf 'backend=ufw\nactive=%s\nblock_all=%s\nstealth=%s\nlogging=%s\n' \
        "$active" "$block_all" "$stealth" "$logging"
}

status_firewalld() {
    active=0
    if firewall-cmd --state >/dev/null 2>&1 || systemctl is-active --quiet firewalld 2>/dev/null; then
        active=1
    fi
    zone=$(firewall-cmd --get-default-zone 2>/dev/null || echo "")
    block_all=0
    case "$zone" in drop|block) block_all=1 ;; esac
    stealth=0
    if [ "$active" -eq 1 ] && firewall-cmd --query-icmp-block=echo-request >/dev/null 2>&1; then
        stealth=1
    fi
    logging="off"
    if [ "$active" -eq 1 ]; then
        lv=$(firewall-cmd --get-log-denied 2>/dev/null || echo "off")
        [ -n "$lv" ] && logging="$lv"
    fi
    printf 'backend=firewalld\nactive=%s\nblock_all=%s\nstealth=%s\nlogging=%s\nzone=%s\n' \
        "$active" "$block_all" "$stealth" "$logging" "$zone"
}

case "$cmd" in
    status)
        case "$(detect_backend)" in
            ufw) status_ufw ;;
            firewalld) status_firewalld ;;
            *) printf 'backend=none\nactive=0\nblock_all=0\nstealth=0\nlogging=off\n' ;;
        esac
        ;;
    set-enabled)
        be=${2:-$(detect_backend)}
        on=${3:-0}
        command -v pkexec >/dev/null 2>&1 || { echo "pkexec is not installed." >&2; exit 127; }
        case "$be:$on" in
            ufw:1) pkexec sh -c 'ufw --force enable && (systemctl enable --now ufw 2>/dev/null || true)' ;;
            ufw:0) pkexec ufw disable ;;
            firewalld:1) pkexec systemctl enable --now firewalld ;;
            firewalld:0) pkexec systemctl disable --now firewalld ;;
            *) echo "No supported firewall backend." >&2; exit 1 ;;
        esac
        ;;
    set-options)
        be=${2:-$(detect_backend)}
        block_all=${3:-1}; stealth=${4:-0}; logging=${5:-1}
        command -v pkexec >/dev/null 2>&1 || { echo "pkexec is not installed." >&2; exit 127; }
        case "$be" in
            ufw)
                pkexec sh -c '
                    if [ "$1" = "1" ]; then ufw default deny incoming; else ufw default allow incoming; fi
                    if [ "$3" = "1" ]; then ufw logging low; else ufw logging off; fi
                    if [ -w /etc/ufw/before.rules ]; then
                        [ "$2" = "1" ] && sub="s/ACCEPT/DROP/" || sub="s/DROP/ACCEPT/"
                        sed -i "/-A ufw-before-input -p icmp --icmp-type echo-request -j/$sub" /etc/ufw/before.rules
                    fi
                    ufw reload
                ' ufw-opts "$block_all" "$stealth" "$logging"
                ;;
            firewalld)
                pkexec sh -c '
                    if [ "$1" = "1" ]; then firewall-cmd --set-default-zone=drop; else firewall-cmd --set-default-zone=public; fi
                    if [ "$3" = "1" ]; then firewall-cmd --set-log-denied=all; else firewall-cmd --set-log-denied=off; fi
                    [ "$2" = "1" ] && act=--add-icmp-block || act=--remove-icmp-block
                    firewall-cmd --permanent "${act}=echo-request" || true
                    firewall-cmd --reload
                ' fwd-opts "$block_all" "$stealth" "$logging"
                ;;
            *) echo "No supported firewall backend." >&2; exit 1 ;;
        esac
        ;;
    *)
        echo "usage: firewall-ctl.sh status | set-enabled <backend> <1|0> | set-options <backend> <block> <stealth> <log>" >&2
        exit 2
        ;;
esac
