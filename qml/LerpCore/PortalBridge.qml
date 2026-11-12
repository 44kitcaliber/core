pragma Singleton

import QtQuick
import Quickshell
import Quickshell.Io
import Quickshell.Hyprland

Scope {
    id: root

    readonly property string socketPath: (Quickshell.env("XDG_RUNTIME_DIR") || "/tmp") + "/lerp-globalshortcuts.sock"
    property var activeBindings: []
    property var portalSocket: null

    signal promptRequested(var payload)
    signal remotePromptRequested(var payload)
    signal promptClosed(string requestId)

    function sendJson(obj) {
        if (!portalSocket || !portalSocket.connected) return false;
        try {
            portalSocket.write(JSON.stringify(obj) + "\n");
            portalSocket.flush();
            return true;
        } catch (e) {
            return false;
        }
    }

    function sendEvent(appId, shortcutId, pressed) {
        sendJson({ type: "event", appId: appId, shortcutId: shortcutId, pressed: pressed, timestamp: Date.now() });
    }

    function sendShortcutsResult(requestId, accepted, triggers) {
        sendJson({ type: "prompt_result", requestId: requestId, accepted: accepted, triggers: triggers || ({}) });
    }

    function sendRemoteResult(requestId, accepted, remember) {
        sendJson({ type: "remote_result", requestId: requestId, accepted: accepted, remember: !!remember });
    }

    function handleMessage(line) {
        var text = String(line || "").trim();
        if (text === "") return;
        var msg = null;
        try { msg = JSON.parse(text); } catch (e) { return; }
        if (!msg || typeof msg !== "object") return;

        if (msg.type === "sync" && Array.isArray(msg.bindings)) {
            activeBindings = msg.bindings;
        } else if (msg.type === "prompt") {
            promptRequested(msg);
        } else if (msg.type === "remote_prompt") {
            remotePromptRequested(msg);
        } else if (msg.type === "close_prompt") {
            promptClosed(String(msg.requestId || ""));
        }
    }

    SocketServer {
        id: portalServer
        active: true
        path: root.socketPath
        handler: Socket {
            id: sock
            onConnectedChanged: {
                if (connected) {
                    root.portalSocket = sock;
                    sock.write(JSON.stringify({ type: "hello" }) + "\n");
                    sock.flush();
                } else if (root.portalSocket === sock) {
                    root.portalSocket = null;
                }
            }
            parser: SplitParser {
                onRead: line => root.handleMessage(line)
            }
        }
    }

    Instantiator {
        model: root.activeBindings
        delegate: GlobalShortcut {
            required property var modelData
            appid: "lerp-gs"
            name: modelData.key
            description: modelData.description
            onPressed: root.sendEvent(modelData.appId, modelData.shortcutId, true)
            onReleased: root.sendEvent(modelData.appId, modelData.shortcutId, false)
        }
    }
}
