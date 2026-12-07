#!/bin/sh
# Open a folder, or the Trash, in the user's default file manager.
# Usage: open-folder.sh [DIR | trash:///]   (no argument opens $HOME)
# The default is the inode/directory handler from mimeapps.list as GIO resolves it;
# xdg-mime 1.2 drops entries whose Exec program is quoted (Arke writes one), so it is
# only a second opinion.

target=${1:-$HOME}
data_home=${XDG_DATA_HOME:-$HOME/.local/share}
trash=0
case $target in
    trash:*)
        trash=1
        target="$data_home/Trash/files"
        mkdir -p "$target"
        ;;
esac
if [ ! -d "$target" ]; then
    printf 'open-folder: not a directory: %s\n' "$target" >&2
    exit 1
fi

data_dirs="$data_home:${XDG_DATA_DIRS:-/usr/local/share:/usr/share}"

find_desktop_file() {
    alt=$(printf '%s' "$1" | tr '-' '/')
    old_ifs=$IFS
    IFS=:
    for d in $data_dirs; do
        for f in "$d/applications/$1" "$d/applications/$alt"; do
            if [ -n "$d" ] && [ -f "$f" ]; then
                IFS=$old_ifs
                printf '%s\n' "$f"
                return 0
            fi
        done
    done
    IFS=$old_ifs
    return 1
}

# key=value from the [Desktop Entry] group.
entry_key() {
    awk -v k="$2" '
        /^\[Desktop Entry\]/ { on = 1; next }
        /^\[/ { if (on) exit }
        on {
            i = index($0, "=")
            if (i && substr($0, 1, i - 1) == k) { print substr($0, i + 1); exit }
        }' "$1"
}

# Usable as a graphical folder opener: not a terminal app, has an Exec line,
# and (when $2 is 1) declares the FileManager category.
entry_ok() {
    [ -n "$(entry_key "$1" Exec)" ] || return 1
    case $(entry_key "$1" Terminal) in true|1) return 1 ;; esac
    cats=";$(entry_key "$1" Categories);"
    case $cats in *";TerminalEmulator;"*) return 1 ;; esac
    if [ "${2:-0}" = 1 ]; then
        case $cats in *";FileManager;"*) ;; *) return 1 ;; esac
    fi
    return 0
}

# What to hand the entry: URI-taking file managers get trash:/// (GIO/KIO list it
# natively); path-only ones (%f/%F, e.g. Arke) get the Trash files folder.
launch_arg() {
    if [ "$trash" = 1 ]; then
        case $(entry_key "$1" Exec) in *%[uU]*) printf 'trash:///\n'; return ;; esac
    fi
    printf '%s\n' "$target"
}

launch_entry() {
    arg=$(launch_arg "$1")
    if command -v gio >/dev/null 2>&1 && gio launch "$1" "$arg" >/dev/null 2>&1; then
        return 0
    fi
    if command -v gtk-launch >/dev/null 2>&1 && gtk-launch "$(basename "$1" .desktop)" "$arg" >/dev/null 2>&1; then
        return 0
    fi
    # Field codes dropped, the target appended; eval honours the spec's quoting.
    cmd=$(entry_key "$1" Exec | sed -E 's/%[fFuUdDnNickvm]//g; s/%%/%/g')
    [ -n "$cmd" ] || return 1
    eval "set -- $cmd" 2>/dev/null || return 1
    command -v "$1" >/dev/null 2>&1 || return 1
    setsid -f "$@" "$arg" >/dev/null 2>&1 </dev/null
}

default_ids() {
    if command -v gio >/dev/null 2>&1; then
        LC_ALL=C gio mime inode/directory 2>/dev/null \
            | sed -n '1s/^Default application for .*: *\([^ ]*\.desktop\)$/\1/p'
    fi
    if command -v xdg-mime >/dev/null 2>&1; then
        xdg-mime query default inode/directory 2>/dev/null
    fi
}

tried=" "
for id in $(default_ids); do
    case $tried in *" $id "*) continue ;; esac
    tried="$tried$id "
    if file=$(find_desktop_file "$id") && entry_ok "$file" 0 && launch_entry "$file"; then
        exit 0
    fi
done

# No usable default: any installed handler that calls itself a file manager.
old_ifs=$IFS
IFS=:
for d in $data_dirs; do
    IFS=$old_ifs
    cache="$d/applications/mimeinfo.cache"
    [ -f "$cache" ] || continue
    handlers=$(sed -n 's/^inode\/directory=//p' "$cache" | head -n 1)
    IFS=';'
    for id in $handlers; do
        IFS=$old_ifs
        case $tried in *" $id "*) continue ;; esac
        tried="$tried$id "
        if file=$(find_desktop_file "$id") && entry_ok "$file" 1 && launch_entry "$file"; then
            exit 0
        fi
    done
    IFS=:
done
IFS=$old_ifs

# Last resort when no desktop entry is registered at all.
for fm in dolphin nautilus thunar nemo pcmanfm-qt pcmanfm caja; do
    command -v "$fm" >/dev/null 2>&1 || continue
    if [ "$trash" = 1 ]; then arg=trash:///; else arg=$target; fi
    setsid -f "$fm" "$arg" >/dev/null 2>&1 </dev/null && exit 0
done
if command -v xdg-open >/dev/null 2>&1; then
    exec xdg-open "$target"
fi

printf 'open-folder: no graphical file manager found for: %s\n' "$target" >&2
exit 1
