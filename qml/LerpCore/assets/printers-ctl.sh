#!/bin/sh
# CUPS and SANE helper (JSON status/scanners/jobs and queue control).
set -eu

HERE=$(CDPATH='' cd -- "$(dirname -- "$0")" && pwd)
. "$HERE/_common.sh"

cfg_home=${XDG_CONFIG_HOME:-$HOME/.config}
paper_file="$cfg_home/lerp/paper-size"

detect_paper() {
    if [ -r "$paper_file" ]; then
        case "$(tr -d ' \r\n' < "$paper_file")" in
            A4) printf 'A4'; return ;;
            Letter) printf 'Letter'; return ;;
            Legal) printf 'Legal'; return ;;
        esac
    fi
    if command -v lpoptions >/dev/null 2>&1; then
        m=$(lpoptions 2>/dev/null | tr ' ' '\n' | sed -n 's/^media=//p' | head -n1 || true)
        case "$m" in
            *A4*|*a4*) printf 'A4'; return ;;
            *Legal*|*legal*) printf 'Legal'; return ;;
            *Letter*|*letter*) printf 'Letter'; return ;;
        esac
    fi
    if [ -r /etc/papersize ]; then
        case "$(tr -d ' \r\n' < /etc/papersize)" in
            a4|A4) printf 'A4'; return ;;
            legal|Legal) printf 'Legal'; return ;;
            letter|Letter) printf 'Letter'; return ;;
        esac
    fi
    if command -v locale >/dev/null 2>&1; then
        case "$(locale -k LC_PAPER 2>/dev/null | sed -n 's/^height=//p' | head -n1 || true)" in
            297) printf 'A4'; return ;;
            356) printf 'Legal'; return ;;
            279) printf 'Letter'; return ;;
        esac
    fi
    printf 'A4'
}

cmd_status() {
    paper=$(detect_paper)
    if ! command -v lpstat >/dev/null 2>&1; then
        printf '{"cupsAvailable":false,"cupsError":"The CUPS client (lpstat) is not installed. Install cups-client to manage printers.","defaultPrinter":"","paperSize":"%s","totalJobs":0,"queues":[]}\n' \
            "$(json_escape "$paper")"
        return 0
    fi

    if ! out=$(lpstat -p -d 2>&1); then
        printf '{"cupsAvailable":false,"cupsError":"Could not query CUPS. Is the printing service running?","defaultPrinter":"","paperSize":"%s","totalJobs":0,"queues":[]}\n' \
            "$(json_escape "$paper")"
        return 0
    fi

    def=$(printf '%s\n' "$out" | sed -n 's/^system default destination:[[:space:]]*//p' | head -n1)
    jobs_raw=$(lpstat -o 2>/dev/null || true)
    total_jobs=0
    if [ -n "$jobs_raw" ]; then
        total_jobs=$(printf '%s\n' "$jobs_raw" | sed '/^$/d' | wc -l | tr -d ' ')
    fi

    printf '{"cupsAvailable":true,"cupsError":"","defaultPrinter":"%s","paperSize":"%s","totalJobs":%s,"queues":[' \
        "$(json_escape "$def")" "$(json_escape "$paper")" "${total_jobs:-0}"

    first=1
    printf '%s\n' "$out" | while IFS= read -r line; do
        case "$line" in
            'printer '*)
                rest=${line#'printer '}
                name=${rest%% *}
                [ -n "$name" ] || continue
                paused="false"; status="Idle"
                case "$rest" in
                    *disabled*) paused="true"; status="Paused" ;;
                    *now\ printing*) status="Printing" ;;
                esac
                qjobs=0
                if [ -n "$jobs_raw" ]; then
                    qjobs=$(printf '%s\n' "$jobs_raw" | awk -v q="$name" 'index($1, q "-") == 1 { c++ } END { print c+0 }')
                fi
                if [ "$first" -eq 1 ]; then first=0; else printf ','; fi
                printf '{"name":"%s","paused":%s,"status":"%s","jobs":%s}' \
                    "$(json_escape "$name")" "$paused" "$status" "${qjobs:-0}"
                ;;
        esac
    done
    printf ']}\n'
}

cmd_scanners() {
    command -v scanimage >/dev/null 2>&1 || { printf '[]\n'; return 0; }
    out=$(timeout 4 scanimage -L 2>/dev/null || true)
    printf '['
    first=1
    printf '%s\n' "$out" | while IFS= read -r line; do
        case "$line" in
            "device \`"*)
                dev=$(printf '%s' "$line" | sed -n "s/^device \`\([^']*\)'.*/\1/p")
                desc=$(printf '%s' "$line" | sed -n "s/^device \`[^']*' is a \(.*\)/\1/p")
                [ -n "$dev" ] || continue
                if [ "$first" -eq 1 ]; then first=0; else printf ','; fi
                printf '{"device":"%s","name":"%s"}' "$(json_escape "$dev")" "$(json_escape "${desc:-$dev}")"
                ;;
        esac
    done
    printf ']\n'
}

cmd_jobs() {
    q="${1:-}"
    if [ -z "$q" ] || ! command -v lpstat >/dev/null 2>&1; then
        printf '[]\n'
        return 0
    fi
    out=$(lpstat -o "$q" 2>/dev/null || true)
    printf '['
    first=1
    printf '%s\n' "$out" | while read -r id owner size _; do
        [ -n "$id" ] || continue
        if [ "$first" -eq 1 ]; then first=0; else printf ','; fi
        printf '{"id":"%s","owner":"%s","size":"%s"}' \
            "$(json_escape "$id")" "$(json_escape "$owner")" "$(json_escape "$size")"
    done
    printf ']\n'
}

cmd_set_paper() {
    sz="${1:-}"
    case "$sz" in
        A4|Letter|Legal) ;;
        *) printf 'Invalid paper size\n' >&2; exit 2 ;;
    esac
    mkdir -p "$cfg_home/lerp"
    printf '%s\n' "$sz" > "$paper_file"
    if command -v lpoptions >/dev/null 2>&1; then
        lpoptions -o "media=$sz" >/dev/null 2>&1 || true
    fi
}

case "${1:-}" in
    status) cmd_status ;;
    scanners) cmd_scanners ;;
    jobs) cmd_jobs "${2:-}" ;;
    set-default) [ -n "${2:-}" ] && lpoptions -d "$2" ;;
    set-paper) cmd_set_paper "${2:-}" ;;
    pause) [ -n "${2:-}" ] && cupsdisable "$2" ;;
    resume) [ -n "${2:-}" ] && cupsenable "$2" ;;
    cancel) [ -n "${2:-}" ] && cancel -a "$2" ;;
    *)
        printf 'usage: %s status|scanners|jobs|set-default|set-paper|pause|resume|cancel\n' "$0" >&2
        exit 2
        ;;
esac
