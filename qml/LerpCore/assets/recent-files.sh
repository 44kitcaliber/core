#!/usr/bin/env bash

N="${1:-40}"
case "$N" in
    ''|*[!0-9]*) N=40 ;;
esac
if [ "$N" -le 0 ] 2>/dev/null; then
    exit 0
fi

TAB=$(printf '\t')

collect_entries() {
    home_dir="${HOME%/}"
    seen_dirs=""

    add_and_scan_dir() {
        d="${1%/}"
        [ -n "$d" ] || return 0
        [ "$d" != "$home_dir" ] || return 0
        [ -d "$d" ] || return 0
        case "$seen_dirs" in
            *"$TAB$d$TAB"*) return 0 ;;
        esac
        seen_dirs="$seen_dirs$TAB$d$TAB"

        find -H "$d" -mindepth 1 -maxdepth 3 \
            \( -name '.*' -o -name 'node_modules' -o -name '__pycache__' \) -prune \
            -o -type f -printf '%T@\t%C@\t%y\t%p\n' 2>/dev/null
        find -H "$d" -mindepth 1 -maxdepth 2 \
            \( -name '.*' -o -name 'node_modules' -o -name '__pycache__' \) -prune \
            -o -type d -printf '%T@\t%C@\t%y\t%p\n' 2>/dev/null
    }

    if command -v xdg-user-dir >/dev/null 2>&1; then
        for key in DOWNLOAD DOCUMENTS DESKTOP PICTURES VIDEOS MUSIC; do
            add_and_scan_dir "$(xdg-user-dir "$key" 2>/dev/null)"
        done
    fi

    for sub in Downloads Documents Desktop Pictures Videos Music Applications; do
        add_and_scan_dir "$home_dir/$sub"
    done

    if [ -d "$home_dir" ]; then
        find "$home_dir" -mindepth 1 -maxdepth 1 \
            ! -name '.*' ! -name 'node_modules' ! -name '__pycache__' \
            \( -type f -o -type d \) -printf '%T@\t%C@\t%y\t%p\n' 2>/dev/null
    fi

    xbel="${XDG_DATA_HOME:-$HOME/.local/share}/recently-used.xbel"
    if [ -f "$xbel" ]; then
        LC_ALL=C awk '
            BEGIN {
                RS = ">"
                for (i = 0; i < 10; i++) h[sprintf("%d", i)] = i
                h["a"] = h["A"] = 10; h["b"] = h["B"] = 11; h["c"] = h["C"] = 12
                h["d"] = h["D"] = 13; h["e"] = h["E"] = 14; h["f"] = h["F"] = 15
                cnt = 0
            }
            function pct_decode(s,    out, i, len, c, c1, c2, code) {
                gsub(/&amp;/, "\\&", s)
                gsub(/&lt;/, "<", s)
                gsub(/&gt;/, ">", s)
                gsub(/&quot;/, "\"", s)
                gsub(/&apos;/, "'"'"'", s)
                out = ""
                len = length(s)
                for (i = 1; i <= len; i++) {
                    c = substr(s, i, 1)
                    if (c == "%" && i + 2 <= len) {
                        c1 = substr(s, i + 1, 1)
                        c2 = substr(s, i + 2, 1)
                        if ((c1 in h) && (c2 in h)) {
                            code = h[c1] * 16 + h[c2]
                            if (code == 0 || code == 10 || code == 13) return ""
                            out = out sprintf("%c", code)
                            i += 2
                            continue
                        }
                    }
                    out = out c
                }
                return out
            }
            function get_attr(rec, name,    pat, s) {
                pat = "[ \t\r\n]" name "=\"[^\"]*\""
                if (match(rec, pat)) {
                    s = substr(rec, RSTART, RLENGTH)
                    sub(/^[^"]*"/, "", s)
                    sub(/"$/, "", s)
                    return s
                }
                return ""
            }
            /<bookmark[ \t\r\n]/ {
                href = get_attr($0, "href")
                if (href !~ /^file:\/\//) next
                ts = get_attr($0, "visited")
                if (ts == "") ts = get_attr($0, "modified")
                if (ts == "") ts = get_attr($0, "added")
                if (ts == "") next
                sub(/^file:\/\//, "", href)
                if (href ~ /^localhost\//) sub(/^localhost/, "", href)
                if (href !~ /^\//) next
                path = pct_decode(href)
                if (path == "") next
                ring[cnt % 120] = ts "\t" path
                cnt++
            }
            END {
                start = (cnt > 120) ? cnt - 120 : 0
                for (i = start; i < cnt; i++) {
                    print ring[i % 120]
                }
            }
        ' "$xbel" | while IFS= read -r line; do
            ts="${line%%"$TAB"*}"
            path="${line#*"$TAB"}"
            [ -n "$ts" ] && [ -n "$path" ] || continue
            [ -e "$path" ] || continue
            epoch=$(date -d "$ts" +%s 2>/dev/null) || continue
            [ -n "$epoch" ] || continue
            if [ -d "$path" ]; then
                typ="d"
            elif [ -f "$path" ]; then
                typ="f"
            else
                continue
            fi
            printf '%s\t%s\t%s\t%s\n' "$epoch" "$epoch" "$typ" "$path"
        done
    fi
}

collect_entries | awk -F'\t' '
    {
        m = int($1)
        c = int($2)
        ep = (m > c ? m : c)
        typ = $3
        if (ep <= 0 || (typ != "f" && typ != "d") || NF < 4) next
        path = $4
        for (i = 5; i <= NF; i++) path = path "\t" $i
        if (path == "") next
        if (path ~ /\.(part|crdownload|tmp|swp)$/) next
        if (index(path, "/.cache/") > 0 || index(path, "/.local/share/Trash/") > 0) next
        printf "%d\t%s\t%s\n", ep, typ, path
    }
' | LC_ALL=C sort -t"$TAB" -k1,1nr | awk -F'\t' -v limit="$N" '
    {
        path = $3
        for (i = 4; i <= NF; i++) path = path "\t" $i
        if (path in seen) next
        seen[path] = 1
        if (count < limit) {
            print $1 "\t" $2 "\t" path
            count++
        }
    }
'
