#!/bin/sh
# Password, PAM, and fprintd reader/enrollment facts (key=value).

u="${USER:-$(id -un 2>/dev/null)}"

pw_state="set"
if command -v passwd >/dev/null 2>&1; then
    code=$(passwd -S "$u" 2>/dev/null | awk '{ print $2 }')
    case "$code" in
        P|PS) pw_state="set" ;;
        NP)   pw_state="none" ;;
        L|LK) pw_state="locked" ;;
    esac
fi

pam=0
grep -rqs 'pam_fprintd\.so' /etc/pam.d 2>/dev/null && pam=1
printf 'passwd_status=%s\npam=%s\n' "$pw_state" "$pam"

if ! command -v fprintd-list >/dev/null 2>&1; then
    printf 'installed=0\nhas_reader=0\nreader=\n'
    exit 0
fi

echo "installed=1"
out=$(timeout 4 fprintd-list "$u" 2>&1 || true)

if printf '%s\n' "$out" | grep -qiE 'No devices available|No devices found|GDBus\.Error|Could not connect'; then
    printf 'has_reader=0\nreader=\n'
    exit 0
fi

reader=$(printf '%s\n' "$out" | sed -n 's/^found [0-9]* devices.*//; s/^Device at .*//; s/^Using device .*//; s/^Fingerprints for user .* on \(.*\):/\1/p' | head -n 1)
if [ -z "$reader" ]; then
    printf 'has_reader=0\nreader=\n'
    exit 0
fi

printf 'has_reader=1\nreader=%s\n' "$reader"
printf '%s\n' "$out" | awk '/^[ \t]*-[ \t]+/ {
    sub(/^[ \t]*-[ \t]+/, "");
    gsub(/[ \t]+$/, "");
    if ($0 != "") print "finger=" $0;
}'
exit 0
