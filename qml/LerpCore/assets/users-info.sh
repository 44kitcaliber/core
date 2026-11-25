#!/bin/sh
# Local user accounts and display-manager auto-login facts (key=value, no root).

me="${USER:-$(id -un 2>/dev/null)}"
auto_user=""; auto_src=""

for f in /etc/gdm/custom.conf /etc/gdm3/custom.conf; do
    [ -r "$f" ] || continue
    if grep -qiE '^[ \t]*AutomaticLoginEnable[ \t]*=[ \t]*(true|1|yes)' "$f" 2>/dev/null; then
        u=$(sed -n 's/^[ \t]*AutomaticLogin[ \t]*=[ \t]*\([^# \t]*\).*/\1/p' "$f" 2>/dev/null | head -n 1)
        if [ -n "$u" ]; then auto_user="$u"; auto_src="GDM"; break; fi
    fi
done

if [ -z "$auto_user" ]; then
    for f in /etc/sddm.conf /etc/sddm.conf.d/*.conf; do
        [ -r "$f" ] || continue
        u=$(awk '/^\[Autologin\]/{in_sec=1; next} /^\[/{in_sec=0} in_sec && /^[ \t]*User[ \t]*=/{sub(/^[^=]*=[ \t]*/, ""); gsub(/[ \t\r]+$/, ""); if ($0 != "") { print; exit }}' "$f" 2>/dev/null)
        if [ -n "$u" ]; then auto_user="$u"; auto_src="SDDM"; break; fi
    done
fi

if [ -z "$auto_user" ] && [ -r /etc/lightdm/lightdm.conf ]; then
    u=$(sed -n 's/^[ \t]*autologin-user[ \t]*=[ \t]*\([^# \t]*\).*/\1/p' /etc/lightdm/lightdm.conf 2>/dev/null | head -n 1)
    [ -n "$u" ] && { auto_user="$u"; auto_src="LightDM"; }
fi

if [ -z "$auto_user" ] && [ -r /etc/greetd/config.toml ]; then
    u=$(awk '/^\[initial_session\]/{in_sec=1; next} /^\[/{in_sec=0} in_sec && /^[ \t]*user[ \t]*=/{gsub(/.*=[ \t]*"|".*/, ""); if ($0 != "") { print; exit }}' /etc/greetd/config.toml 2>/dev/null)
    [ -n "$u" ] && { auto_user="$u"; auto_src="greetd"; }
fi

printf 'self=%s\nautologin_user=%s\nautologin_src=%s\n' "$me" "$auto_user" "$auto_src"

admins=""
for grp in wheel sudo adm; do
    line=$(getent group "$grp" 2>/dev/null || true)
    [ -n "$line" ] || continue
    members=${line##*:}
    [ -n "$members" ] && admins="$admins,$members"
done
admins="$admins,"

getent passwd 2>/dev/null | awk -F: '$3 >= 1000 && $3 < 65534 && $7 !~ /(nologin|false)$/ { print $1 "\t" $3 "\t" $5 "\t" $6 "\t" $7 }' | while IFS='	' read -r login uid gecos home shell; do
    full=${gecos%%,*}
    is_admin=0
    case "$admins" in *",$login,"*) is_admin=1 ;; esac
    icon=""
    for cand in "$home/.face" "$home/.face.icon" "/var/lib/AccountsService/icons/$login"; do
        if [ -f "$cand" ] && [ -r "$cand" ]; then icon="$cand"; break; fi
    done
    is_self=0
    [ "$login" = "$me" ] && is_self=1
    printf 'user=%s\t%s\t%s\t%s\t%s\t%s\t%s\t%s\n' "$is_self" "$login" "$uid" "$full" "$is_admin" "$home" "$shell" "$icon"
done | sort -t'	' -k1,1nr -k2,2
exit 0
