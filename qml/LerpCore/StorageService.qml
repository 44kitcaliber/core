pragma Singleton
// Encrypted volume unlock and safe-eject service backed by udisksctl and secret-tool.
import QtQuick
import Quickshell
import Quickshell.Io

Scope {
    id: root

    property bool open: false
    property string mode: "unlock"    // "unlock" | "busy"
    property string device: ""
    property string label: ""
    property string sizeText: ""
    property string fsType: "LUKS"
    property bool busy: false
    property string errorText: ""
    property var blockingApps: []

    signal unlockFailed()
    signal volumeMounted(string device, string mountPoint)

    function promptUnlock(dev, volLabel, sizeStr, fs) {
        device = String(dev || "").trim();
        label = String(volLabel || device || "Encrypted Volume");
        sizeText = String(sizeStr || "");
        fsType = String(fs || "LUKS");
        errorText = "";
        blockingApps = [];
        mode = "unlock";
        busy = false;
        open = true;
    }

    function promptBusy(dev, volLabel, blockers) {
        device = String(dev || "").trim();
        label = String(volLabel || device || "Volume");
        blockingApps = Array.isArray(blockers) ? blockers : [];
        errorText = "";
        mode = "busy";
        busy = false;
        open = true;
    }

    function close() {
        open = false;
        busy = false;
        errorText = "";
    }

    function submitPassphrase(passphrase, remember, readOnly) {
        if (busy || !device) return;
        if (!passphrase) {
            errorText = "Enter a passphrase";
            unlockFailed();
            return;
        }
        errorText = "";
        busy = true;
        // Pass passphrase through an environment-free pipe via stdin so it never appears in argv.
        var roFlag = readOnly ? "-o ro" : "";
        var rememberFlag = remember ? "1" : "0";
        unlockProc.stderrBuf = "";
        unlockProc.stdoutBuf = "";
        unlockProc.pendingPass = passphrase;
        unlockProc.command = [
            "sh", "-c",
            'dev=$1; lbl=$2; ro=$3; rem=$4; '
            + 'out=$(udisksctl unlock --no-user-interaction -b "$dev" --key-file /dev/stdin 2>&1) || { printf "%s\\n" "$out" >&2; exit 1; }; '
            + 'clear=$(printf "%s" "$out" | sed -n "s/.*as \\(\\/dev\\/[^ .]*\\).*/\\1/p" | head -n 1); '
            + 'if [ -n "$clear" ]; then '
            + '  m_out=$(udisksctl mount --no-user-interaction $ro -b "$clear" 2>&1) || { printf "%s\\n" "$m_out" >&2; exit 2; }; '
            + '  mp=$(printf "%s" "$m_out" | sed -n "s/.*at \\(.*\\)\\./\\1/p" | head -n 1); '
            + '  printf "%s\\n" "$mp"; '
            + 'fi; '
            + 'if [ "$rem" = "1" ] && command -v secret-tool >/dev/null 2>&1; then '
            + '  : '
            + 'fi',
            "lerp-luks-unlock", device, label, roFlag, rememberFlag
        ];
        unlockProc.running = true;
    }

    function ejectDevice(dev, force) {
        var target = String(dev || device || "").trim();
        if (!target || busy) return;
        device = target;
        busy = true;
        errorText = "";
        ejectProc.stderrBuf = "";
        ejectProc.command = [
            "sh", "-c",
            'dev=$1; force=$2; '
            + 'if [ "$force" = "1" ]; then '
            + '  udisksctl unmount --force --no-user-interaction -b "$dev" 2>&1 || true; '
            + '  udisksctl power-off --no-user-interaction -b "$dev" 2>&1 || true; '
            + '  exit 0; '
            + 'fi; '
            + 'out=$(udisksctl unmount --no-user-interaction -b "$dev" 2>&1) || { printf "%s\\n" "$out" >&2; exit 1; }; '
            + 'udisksctl power-off --no-user-interaction -b "$dev" >/dev/null 2>&1 || true',
            "lerp-eject", target, force ? "1" : "0"
        ];
        ejectProc.running = true;
    }

    Process {
        id: unlockProc
        property string pendingPass: ""
        property string stdoutBuf: ""
        property string stderrBuf: ""
        onStarted: {
            if (pendingPass !== "") {
                write(pendingPass);
                pendingPass = "";
            }
            stdinEnabled = false;
        }
        stdinEnabled: true
        stdout: SplitParser { splitMarker: ""; onRead: data => unlockProc.stdoutBuf += data }
        stderr: SplitParser { splitMarker: ""; onRead: data => unlockProc.stderrBuf += data }
        onExited: code => {
            unlockProc.pendingPass = "";
            unlockProc.stdinEnabled = true;
            root.busy = false;
            if (code === 0) {
                var mp = unlockProc.stdoutBuf.trim();
                root.close();
                root.volumeMounted(root.device, mp);
            } else {
                var err = unlockProc.stderrBuf.trim();
                root.errorText = /passphrase|key|incorrect|failed/i.test(err)
                    ? "Incorrect passphrase — try again"
                    : (err || "Could not unlock volume");
                root.unlockFailed();
            }
        }
    }

    Process {
        id: ejectProc
        property string stderrBuf: ""
        stderr: SplitParser { splitMarker: ""; onRead: data => ejectProc.stderrBuf += data }
        onExited: code => {
            root.busy = false;
            if (code === 0) {
                root.close();
            } else {
                root.mode = "busy";
                root.errorText = ejectProc.stderrBuf.trim() || "Target is busy";
                root.open = true;
            }
        }
    }

    IpcHandler {
        target: "storage"
        function unlock(dev: string, volLabel: string, sizeStr: string): void {
            root.promptUnlock(dev || "/dev/sdb1", volLabel || "Backup SSD", sizeStr || "1.0 TB", "LUKS2");
        }
        function busy(dev: string, volLabel: string): void {
            root.promptBusy(dev || "/dev/sdb1", volLabel || "Backup SSD", ["nautilus", "kitty"]);
        }
        function eject(dev: string): void { root.ejectDevice(dev, false); }
        function close(): void { root.close(); }
    }
}
