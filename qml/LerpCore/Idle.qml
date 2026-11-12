import QtQuick
import Quickshell
import Quickshell.Hyprland
import Quickshell.Wayland
import Quickshell.Io
import LerpSystem

QtObject {
    id: root

    readonly property int lockMinutes: root.minutes(Settings.bar ? Settings.bar.idleLockMinutes : 10, 10)
    readonly property int blankMinutes: root.minutes(Settings.bar ? Settings.bar.idleBlankMinutes : 20, 20)
    readonly property int suspendMinutes: root.minutes(Settings.bar ? Settings.bar.idleSuspendMinutes : 0, 0)

    // Keep Awake holds a logind inhibitor, not a Wayland idle inhibitor.
    readonly property bool keepAwake: Settings.bar ? Settings.bar.keepAwake === true : false
    readonly property bool lockEnabled: !root.keepAwake && root.lockMinutes > 0
    readonly property bool blankEnabled: !root.keepAwake && root.blankMinutes > 0
    readonly property bool suspendEnabled: !root.keepAwake && root.suspendMinutes > 0

    readonly property string lockHelper: Paths.config("quickshell/LerpLock/lock-via-ipc.sh")

    // Only unblank displays that this service blanked.
    property bool displayBlanked: false

    function minutes(value, fallback) {
        // Reject null, "", NaN, and negatives so invalid values do not turn into 0 (off).
        if (typeof value === "string" && /^[0-9]+$/.test(value)) value = Number(value);
        if (typeof value !== "number" || !isFinite(value) || value < 0) return fallback;
        return Math.min(1440, Math.floor(value));
    }
    function seconds(value) { return Math.max(1, Math.round(value * 60)); }

    function lockNow() { if (!lockProc.running) lockProc.running = true; }
    property Process lockProc: Process {
        id: lockProc
        command: ["sh", root.lockHelper]
        onExited: (code, status) => {
            if (code !== 0) console.warn("[Idle] lock helper failed (exit " + code + ")");
        }
    }
    function requestDpms(action) {
        var reply = HyprlandRequest.request(Hyprland.requestSocketPath,
            action === "off" ? 'dispatch hl.dsp.dpms({ action = "off" })'
                             : 'dispatch hl.dsp.dpms({ action = "on" })');
        if (reply !== "ok") {
            if (action === "off") root.displayBlanked = false;
            console.warn("[Idle] DPMS " + action + " failed: " + reply);
        }
    }
    function blankDisplay() {
        if (root.displayBlanked) return;
        root.displayBlanked = true;
        root.requestDpms("off");
    }
    function unblankDisplay() {
        if (!root.displayBlanked) return;
        root.displayBlanked = false;
        root.requestDpms("on");
    }
    function suspendNow() {
        // Wait for LerpLock to report active before suspending.
        Quickshell.execDetached(["sh", "-c", 'sh "$1" --wait || true; systemctl suspend', "sh", root.lockHelper]);
    }

    property IdleMonitor lockMonitor: IdleMonitor {
        id: lockMonitorItem
        enabled: root.lockEnabled
        timeout: root.seconds(root.lockEnabled ? root.lockMinutes : 1)
        respectInhibitors: true
        onIsIdleChanged: if (lockMonitorItem.isIdle && root.lockEnabled) root.lockNow()
    }

    property IdleMonitor blankMonitor: IdleMonitor {
        id: blankMonitorItem
        enabled: root.blankEnabled
        timeout: root.seconds(root.blankEnabled ? root.blankMinutes : 1)
        respectInhibitors: true
        onIsIdleChanged: {
            if (blankMonitorItem.isIdle) {
                if (root.blankEnabled) root.blankDisplay();
            } else {
                root.unblankDisplay();
            }
        }
        // Restore DPMS if blanking is turned off while the display is already dark.
        onEnabledChanged: if (!blankMonitorItem.enabled) root.unblankDisplay()
    }

    property IdleMonitor suspendMonitor: IdleMonitor {
        id: suspendMonitorItem
        enabled: root.suspendEnabled
        timeout: root.seconds(root.suspendEnabled ? root.suspendMinutes : 1)
        respectInhibitors: true
        onIsIdleChanged: if (suspendMonitorItem.isIdle && root.suspendEnabled) root.suspendNow()
    }
}
