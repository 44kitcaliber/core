#!/bin/sh
# Root disk, user directory, and mount usage facts (key=value, no root).

# Query without source first so an empty Filesystem field never shifts awk columns.
used=0
root_line=$(df -B1 --output=fstype,size,used,avail,target / 2>/dev/null | awk 'NR==2 { print $1, $2, $3, $4, $5 }')
if [ -n "$root_line" ]; then
    set -- $root_line
    used=$3
    printf 'fs=%s\ntotal=%s\nused=%s\navail=%s\nmount=%s\n' "$1" "$2" "$3" "$4" "$5"
fi
printf 'dev=%s\n' "$(df --output=source / 2>/dev/null | awk 'NR==2 { $1=$1; print }')"

home_dir="${HOME:-}"
data_home="${XDG_DATA_HOME:-$home_dir/.local/share}"

du_bytes() {
    [ -d "$1" ] || { echo 0; return; }
    out=$(timeout 2 du -sb "$1" 2>/dev/null | awk 'NR==1 { print $1 }')
    case "$out" in ''|*[!0-9]*) echo 0 ;; *) echo "$out" ;; esac
}

xdg_dir() {
    cfg="${XDG_CONFIG_HOME:-$home_dir/.config}/user-dirs.dirs"
    if [ -r "$cfg" ]; then
        val=$(sed -n "s/^$1=\"\(.*\)\"$/\1/p" "$cfg" 2>/dev/null | head -n1)
        if [ -n "$val" ]; then
            val=$(printf '%s' "$val" | sed "s|\\\$HOME|$home_dir|g")
            [ -d "$val" ] && { printf '%s' "$val"; return; }
        fi
    fi
    printf '%s' "$home_dir/$2"
}

docs_dir=$(xdg_dir XDG_DOCUMENTS_DIR Documents)
dl_dir=$(xdg_dir XDG_DOWNLOAD_DIR Downloads)
pic_dir=$(xdg_dir XDG_PICTURES_DIR Pictures)
vid_dir=$(xdg_dir XDG_VIDEOS_DIR Videos)
mus_dir=$(xdg_dir XDG_MUSIC_DIR Music)

docs=$(du_bytes "$docs_dir")
dl=$(du_bytes "$dl_dir")
pic=$(du_bytes "$pic_dir")
vid=$(du_bytes "$vid_dir")
mus=$(du_bytes "$mus_dir")

apps=0
for d in /opt /var/lib/flatpak "$data_home/flatpak" "$data_home/applications"; do
    apps=$(( apps + $(du_bytes "$d") ))
done
[ "$apps" -eq 0 ] && [ -d /usr/bin ] && apps=$(du_bytes /usr/bin)

case "$used" in ''|*[!0-9]*) used=0 ;; esac
sys=$(( used - (apps + docs + dl + pic + vid + mus) ))
[ "$sys" -lt 0 ] && sys=0

cat <<EOF
cat=Applications|$apps|apps|/usr/share/applications
cat=Documents|$docs|docs|$docs_dir
cat=Downloads|$dl|downloads|$dl_dir
cat=Pictures|$pic|pictures|$pic_dir
cat=Videos|$vid|videos|$vid_dir
cat=Music|$mus|music|$mus_dir
cat=System|$sys|system|/
EOF

df -B1 -x tmpfs -x devtmpfs -x squashfs -x overlay -x proc -x sysfs -x efivarfs --output=source,fstype,size,used,avail,target 2>/dev/null \
  | awk 'NR>1 && $6 != "/" && $6 !~ /^\/(proc|sys|dev|run|boot|etc|var|usr|nix)/ && $6 !~ /\/\./ {
      if (!seen[$1]++) printf "volume=%s|%s|%s|%s|%s\n", $6, $3, $4, $5, $2
  }'
