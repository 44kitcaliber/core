pragma Singleton

import QtQuick
import Quickshell
import Quickshell.Io
import Quickshell.Hyprland
import Quickshell.Services.Pipewire
import "lib/I18n.js" as I18n
import "lib/Recording.js" as Recording

// Privacy dots come from the PipeWire link graph. The recorder is a short
// shell pipeline started after a delay and stopped through its PID file.
Scope {
    id: root

    property bool recording: false
    property int recSecs: 0
    property bool recRun: false
    property real recGuardUntil: 0
    property bool recAllOutputs: false
    property int recOutputCount: 0
    property string recordFile: ""

    // A process exit only clears the run it was started for.
    property int runSerial: 0
    property int launchedSerial: 0

    readonly property string runtimeSpec: "runtime=${XDG_RUNTIME_DIR:-/tmp}"
    readonly property string micColor: "#FF9F0A"
    readonly property string camColor: "#30D158"
    readonly property string shareColor: "#BF5AF2"

    readonly property var privacy: computePrivacy()
    readonly property var privacyDots: buildDots()
    readonly property bool privacyAny: privacyDots.length > 0
    readonly property var privacyRows: buildRows()

    // Stops recorders left behind by a shell that was killed.
    readonly property string orphanScript: `{ pgrep -x wf-recorder 2>/dev/null; pgrep -x gpu-screen-reco 2>/dev/null; } | while IFS= read -r pid; do
  [ -n "$pid" ] || continue
  parent=$(ps -o ppid= -p "$pid" 2>/dev/null | tr -d " ")
  name=$(ps -o comm= -p "$parent" 2>/dev/null | tr -d " ")
  case "$name" in systemd|init) kill -INT "$pid" 2>/dev/null ;; esac
done
exit 0`

    readonly property string recorderScript: `eval "$1"
target=$2
outputs=$3
audio=$4
multi=$5
pidfile="$runtime/lerp-recorder.pid"
log="$runtime/lerp-recorder.log"
mkdir -p -- "$runtime" 2>/dev/null || true
folder=$(dirname -- "$target")
mkdir -p -- "$folder" 2>/dev/null || { echo "Cannot create recording folder: $folder" >> "$log"; exit 1; }
[ -w "$folder" ] || { echo "Cannot write to recording folder: $folder" >> "$log"; exit 1; }
if [ -f "$pidfile" ]; then
  while IFS= read -r oldpid; do
    case "$(cat "/proc/$oldpid/comm" 2>/dev/null)" in wf-recorder|gpu-screen-reco*) kill -INT "$oldpid" 2>/dev/null ;; esac
  done < "$pidfile"
  sleep 0.6; : > "$pidfile"
fi
rec=""
case "$LERP_RECORDER" in
  wf-recorder) command -v wf-recorder >/dev/null 2>&1 && rec=wf ;;
  gpu-screen-recorder) command -v gpu-screen-recorder >/dev/null 2>&1 && rec=gsr ;;
  *)
    if command -v gpu-screen-recorder >/dev/null 2>&1; then rec=gsr
    elif command -v wf-recorder >/dev/null 2>&1; then rec=wf
    fi ;;
esac
[ -n "$rec" ] || { echo "wf-recorder is not installed (install gpu-screen-recorder or wf-recorder)" >> "$log"; exit 1; }
launch=""
command -v setpriv >/dev/null 2>&1 && launch="setpriv --pdeathsig INT"
stop_all() {
  [ -f "$pidfile" ] && while IFS= read -r s; do [ -n "$s" ] && kill -INT "$s" 2>/dev/null; done < "$pidfile"
  exit 130
}
run_bg() {
  if [ -n "$launch" ]; then
    setpriv --pdeathsig INT "$@" < /dev/null >> "$log" 2>&1 &
  else
    "$@" < /dev/null >> "$log" 2>&1 &
  fi
  echo "$!" >> "$pidfile"
}
finish_multi() {
  if [ "$started" = 0 ]; then echo "No display is available to record" >> "$log"; exit 1; fi
  wait
  missing=0
  IFS='\n'
  for out in $outputs; do
    [ -n "$out" ] || continue
    [ -s "$target-$out.mp4" ] || missing=1
  done
  IFS=$oldIFS
  if [ "$missing" = 1 ]; then echo "One or more displays did not produce a recording" >> "$log"; exit 1; fi
  exit 0
}
if [ "$rec" = gsr ]; then
  if [ "$multi" = 1 ]; then
    : > "$log"
    trap stop_all INT TERM HUP
    started=0; first=1; oldIFS=$IFS
    IFS='\n'
    for out in $outputs; do
      [ -n "$out" ] || continue
      set -- -w "$out" -f 60 -q very_high -o "$target-$out.mp4"
      [ "$audio" = 1 ] && [ "$first" = 1 ] && set -- "$@" -a default_output
      run_bg gpu-screen-recorder "$@"
      started=1; first=0
    done
    IFS=$oldIFS
    finish_multi
  fi
  mon=$(printf "%s\\n" "$outputs" | sed -n "1p")
  [ -n "$mon" ] || mon=screen
  set -- -w "$mon" -f 60 -q very_high -o "$target"
  [ "$audio" = 1 ] && set -- "$@" -a default_output
  exec $launch gpu-screen-recorder "$@" < /dev/null 2>> "$log"
fi
help=$(wf-recorder --help 2>&1 || true)
case "$help" in *--framerate*) framerate=1 ;; *) framerate=0 ;; esac
case "$help" in *--audio*) audio_ok=1 ;; *) audio_ok=0 ;; esac
enc=sw
if [ "$LERP_RECORDER_SW" != 1 ] && command -v ffmpeg >/dev/null 2>&1; then
  encs=$(ffmpeg -hide_banner -encoders 2>/dev/null || true)
  case "$encs" in *" h264_nvenc "*) [ -e /dev/nvidia0 ] && enc=nvenc ;; esac
  if [ "$enc" = sw ]; then
    case "$encs" in *" h264_vaapi "*) [ -e /dev/dri/renderD128 ] && enc=vaapi ;; esac
  fi
fi
if [ "$multi" = 1 ]; then
  : > "$log"
  trap stop_all INT TERM HUP
  started=0; first=1; oldIFS=$IFS
  IFS='\n'
  for out in $outputs; do
    [ -n "$out" ] || continue
    case "$enc" in
      nvenc) set -- -f "$target-$out.mp4" -c h264_nvenc -p preset=p4 -p rc=vbr -p cq=20 -x yuv420p -o "$out" ;;
      vaapi) set -- -f "$target-$out.mp4" -c h264_vaapi -d /dev/dri/renderD128 -p qp=20 -o "$out" ;;
      *) set -- -f "$target-$out.mp4" -p preset=veryfast -p crf=20 -o "$out" ;;
    esac
    [ "$framerate" = 1 ] && set -- "$@" -r 60
    [ "$audio" = 1 ] && [ "$audio_ok" = 1 ] && [ "$first" = 1 ] && set -- "$@" --audio
    run_bg wf-recorder "$@"
    started=1; first=0
  done
  IFS=$oldIFS
  finish_multi
fi
case "$enc" in
  nvenc) set -- -f "$target" -c h264_nvenc -p preset=p4 -p rc=vbr -p cq=20 -x yuv420p ;;
  vaapi) set -- -f "$target" -c h264_vaapi -d /dev/dri/renderD128 -p qp=20 ;;
  *) set -- -f "$target" -p preset=veryfast -p crf=20 ;;
esac
first=$(printf "%s\\n" "$outputs" | sed -n "1p")
[ -n "$first" ] && set -- "$@" -o "$first"
[ "$framerate" = 1 ] && set -- "$@" -r 60
[ "$audio" = 1 ] && [ "$audio_ok" = 1 ] && set -- "$@" --audio
exec $launch wf-recorder "$@" < /dev/null 2>> "$log"`

    readonly property string stopScript: `eval "$1"
pidfile="$runtime/lerp-recorder.pid"
sent=0
[ -f "$pidfile" ] && while IFS= read -r pid; do
  [ -n "$pid" ] && kill -INT "$pid" 2>/dev/null && sent=1
done < "$pidfile"
if [ "$sent" != 1 ]; then
  pkill -INT -x gpu-screen-reco 2>/dev/null || true
  pkill -INT -x wf-recorder 2>/dev/null || true
fi
exit 0`

    readonly property string cleanupScript: `eval "$1"
multi=$2
target=$3
code=$4
expected=$5
log="$runtime/lerp-recorder.log"
notify() { notify-send -a Lerp "$1" "$2"; }
failure_body() {
  command -v gpu-screen-recorder >/dev/null 2>&1 || command -v wf-recorder >/dev/null 2>&1 || { printf "%s" "wf-recorder is not installed (install gpu-screen-recorder or wf-recorder)"; return; }
  tail_text=$(grep -v "^[[:space:]]*$" "$log" 2>/dev/null | tail -n 2)
  if [ -n "$tail_text" ]; then printf "%s" "$tail_text"; else printf "%s" "The recorder exited before writing a file"; fi
}
rm -f -- "$runtime/lerp-recorder.pid"
if [ "$multi" = 1 ]; then
  saved=0
  for file in "$target"-*.mp4; do
    [ -s "$file" ] || continue
    notify "Screen Recording Saved" "$file"
    saved=$((saved + 1))
  done
  if [ "$saved" -lt "$expected" ] || [ "$code" -ne 0 ]; then notify "Screen Recording Failed" "$(failure_body)"; fi
elif [ -s "$target" ]; then
  notify "Screen Recording Saved" "$target"
else
  notify "Screen Recording Failed" "$(failure_body)"
fi
exit 0`

    function str(value) {
        return value === undefined || value === null ? "" : String(value);
    }

    function appName(node) {
        var props = node.properties || {};
        var names = [props["application.name"], props["node.description"],
                     node.description, props["node.name"], node.name];
        var name = "";
        for (var i = 0; i < names.length && name === ""; i++)
            name = str(names[i]);
        name = name.replace(/ (input|output)$/i, "");
        return name === "" ? "An app" : name;
    }

    // "mic", "cam", "share", or "" when the link is not a capture.
    function captureKind(source, target) {
        var targetProps = target.properties || {};
        if (target.type & PwNodeType.AudioInStream) {
            // Sink monitors are playback; peak meters and mixers are not capture.
            if ((source.type & PwNodeType.Sink)
                    || str(targetProps["media.name"]).toLowerCase() === "peak detect"
                    || str(targetProps["application.id"]).indexOf("pavucontrol") >= 0)
                return "";
            return "mic";
        }
        if (!((target.type & PwNodeType.Video) && (source.type & PwNodeType.Video)))
            return "";
        var sourceProps = source.properties || {};
        var nodeName = str(sourceProps["node.name"] !== undefined
                           ? sourceProps["node.name"] : source["node.name"]);
        var camera = sourceProps["device.api"] !== undefined
            || sourceProps["media.role"] === "Camera"
            || nodeName.indexOf("v4l2") === 0
            || nodeName.indexOf("libcamera") === 0;
        return camera ? "cam" : "share";
    }

    function computePrivacy() {
        var result = { mic: [], cam: [], share: [] };
        var groups = Pipewire.linkGroups.values;
        for (var i = 0; i < groups.length; i++) {
            var group = groups[i];
            if (!group || group.state !== PwLinkState.Active || !group.source || !group.target
                    || group.source.type === undefined)
                continue;
            var kind = captureKind(group.source, group.target);
            if (kind === "")
                continue;
            var who = appName(group.target);
            if (result[kind].indexOf(who) < 0)
                result[kind].push(who);
        }
        return result;
    }

    function buildDots() {
        var dots = [];
        if (privacy.mic.length > 0)
            dots.push(micColor);
        if (privacy.cam.length > 0)
            dots.push(camColor);
        if (privacy.share.length > 0 || recording)
            dots.push(shareColor);
        return dots;
    }

    function buildRows() {
        var rows = [];
        if (privacy.mic.length > 0)
            rows.push({ k: "mic", glyph: "mic", c: micColor,
                        title: I18n.tr("Microphone"), sub: privacy.mic.join(", ") });
        if (privacy.cam.length > 0)
            rows.push({ k: "cam", glyph: "camera", c: camColor,
                        title: "Camera", sub: privacy.cam.join(", ") });
        if (privacy.share.length > 0)
            rows.push({ k: "share", glyph: "monitor", c: shareColor,
                        title: I18n.tr("Screen Sharing"), sub: privacy.share.join(", ") });
        if (recording)
            rows.push({ k: "rec", glyph: "monitor", c: shareColor,
                        title: I18n.tr("Screen Recording"), sub: I18n.tr("Recording ") + recTime() });
        return rows;
    }

    function recTime() {
        var minutes = Math.floor(recSecs / 60);
        var seconds = recSecs % 60;
        return minutes + ":" + (seconds < 10 ? "0" : "") + seconds;
    }

    function recordAllOutputsSetting() {
        return !!Settings.bar && Settings.bar.recordAllOutputs === true;
    }

    function recordAudioSetting() {
        return !!Settings.bar && Settings.bar.recordAudio === true;
    }

    function recordDirectory() {
        return Recording.expandDir(Settings.bar ? Settings.bar.recordDir : "",
                                   Quickshell.env("XDG_VIDEOS_DIR"),
                                   Quickshell.env("HOME"));
    }

    function recordOutputs() {
        var focused = Hyprland.focusedMonitor ? Hyprland.focusedMonitor.name : "";
        return Recording.outputNames(Hyprland.monitors.values, focused,
                                     recordAllOutputsSetting());
    }

    function toggleRecording() {
        // Ignore presses within 1.5 s so a double click cannot start and stop in one go.
        var now = Date.now();
        if (now < recGuardUntil)
            return;
        recGuardUntil = now + 1500;

        if (recording) {
            launchDelay.stop();
            recording = false;
            if (recRun) {
                Quickshell.execDetached(["/bin/sh", "-c", stopScript,
                                         "lerp-recorder-stop", runtimeSpec]);
                forceStop.restart();
            }
            return;
        }
        if (recRun || recorder.running)
            return;

        var dir = recordDirectory();
        var outputs = recordOutputs();
        var problem = "";
        if (!Recording.isUsableDir(dir))
            problem = "Choose an absolute recording folder, or leave it empty for Videos.";
        else if (outputs.length === 0)
            problem = "No display is available to record.";
        if (problem !== "") {
            NotificationService.post("Screen Recording Failed", problem);
            return;
        }

        var multi = recordAllOutputsSetting() && outputs.length >= 2;
        runSerial++;
        launchedSerial = 0;
        recAllOutputs = multi;
        recOutputCount = outputs.length;
        recordFile = Recording.target(dir, Qt.formatDateTime(new Date(), "yyyyMMdd-HHmmss"), multi);
        recSecs = 0;
        recording = true;
        launchDelay.restart();
    }

    PwObjectTracker {
        objects: Pipewire.linkGroups.values
    }

    Process {
        id: orphanScan
        command: ["/bin/sh", "-c", root.orphanScript, "lerp-recorder-orphans"]
    }

    Process {
        id: recorder
        running: root.recRun
        onExited: (code, status) => {
            if (root.launchedSerial !== root.runSerial)
                return;
            root.recRun = false;
            launchDelay.stop();
            forceStop.stop();
            root.recording = false;
            root.launchedSerial = 0;
            Quickshell.execDetached(["/bin/sh", "-c", root.cleanupScript,
                                     "lerp-recorder-reap", root.runtimeSpec,
                                     root.recAllOutputs ? "1" : "0", root.recordFile,
                                     String(code), String(root.recOutputCount)]);
        }
    }

    Timer {
        id: launchDelay
        interval: 900
        onTriggered: {
            root.launchedSerial = root.runSerial;
            recorder.command = ["/bin/sh", "-c", root.recorderScript,
                                "lerp-recorder", root.runtimeSpec,
                                root.recordFile, root.recordOutputs().join("\n"),
                                root.recordAudioSetting() ? "1" : "0",
                                root.recAllOutputs ? "1" : "0"];
            root.recRun = true;
        }
    }

    // The recorder gets 10 s to exit after SIGINT before the run is forgotten.
    Timer {
        id: forceStop
        interval: 10000
        onTriggered: root.recRun = false
    }

    Timer {
        id: secondCounter
        interval: 1000
        repeat: true
        running: root.recRun
        onTriggered: root.recSecs++
    }

    Component.onCompleted: orphanScan.running = true
}
