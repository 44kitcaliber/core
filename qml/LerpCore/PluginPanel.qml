import QtQuick
import "."

Window {
    id: win

    property var descriptor: null
    property var pendingPayload: ""
    property bool pendingOpen: false
    property bool closing: false
    property bool opening: false
    property bool closeNotified: false

    readonly property int wantedWidth: (descriptor && descriptor.manifest && descriptor.manifest.panel && descriptor.manifest.panel.width) || 420
    readonly property int wantedHeight: (descriptor && descriptor.manifest && descriptor.manifest.panel && descriptor.manifest.panel.height) || 320
    readonly property bool keepLoaded: !!(descriptor && descriptor.manifest && descriptor.manifest.keepLoaded === true)
    readonly property string logTag: "[panel]"

    title: descriptor ? descriptor.name : "Plugin panel"
    visible: false
    width: wantedWidth
    height: wantedHeight
    color: "transparent"
    flags: Qt.Window | Qt.FramelessWindowHint

    function notifyOpen(payload) { Plugins.surfaceOpen(win, loader.item, payload); }
    function notifyClose() { Plugins.surfaceClose(win, loader.item); }
    function call(method, arg) { return Plugins.surfaceCall(win, loader.item, method, arg); }

    function open(payload) {
        width = wantedWidth;
        height = wantedHeight;
        sizeTimer.restart();
        pendingPayload = payload === undefined ? "" : payload;
        pendingOpen = true;
        win.closeNotified = false;
        visible = true;
        raise();
        requestActivate();
        if (loader.item && pendingOpen) {
            pendingOpen = false;
            win.notifyOpen(pendingPayload);
        }
    }

    function closePanel() {
        pendingOpen = false;
        pendingPayload = "";
        win.notifyClose();
        visible = false;
    }

    Component.onCompleted: {
        if (descriptor) Plugins.registerPanel(descriptor.id, win);
        minimumWidth = wantedWidth;
        maximumWidth = wantedWidth;
        minimumHeight = wantedHeight;
        maximumHeight = wantedHeight;
    }

    Component.onDestruction: if (descriptor) Plugins.unregisterPanel(descriptor.id, win)

    onClosing: {
        pendingOpen = false;
        pendingPayload = "";
        win.notifyClose();
    }

    onVisibleChanged: {
        if (!win.visible) {
            pendingOpen = false;
            pendingPayload = "";
            if (!win.closeNotified) win.notifyClose();
        }
    }

    Timer {
        id: sizeTimer
        interval: 80
        onTriggered: {
            win.width = win.wantedWidth;
            win.height = win.wantedHeight;
        }
    }

    PluginContext {
        id: ctx
        pluginId: win.descriptor ? win.descriptor.id : ""
        manifest: win.descriptor ? win.descriptor.manifest : null
        pluginDir: win.descriptor ? (win.descriptor.dir || win.descriptor.pluginDir || "") : ""
        _firstParty: win.descriptor ? win.descriptor.trusted === true : false
    }

    Loader {
        id: loader
        anchors.fill: parent
        active: win.keepLoaded || win.visible
        source: win.descriptor ? (win.descriptor.panelEntryUrl || "") : ""

        onLoaded: {
            if (!item) return;
            try {
                item.ctx = ctx;
            } catch (e) {
                console.warn(win.logTag, win.descriptor ? win.descriptor.id : "", "cannot take ctx:", e);
            }
            if (item.width !== undefined) item.width = Qt.binding(function() { return win.width; });
            if (item.height !== undefined) item.height = Qt.binding(function() { return win.height; });
            if (win.pendingOpen) {
                win.pendingOpen = false;
                win.notifyOpen(win.pendingPayload);
            }
        }

        onStatusChanged: {
            if (status === Loader.Error) {
                console.warn(win.logTag, win.descriptor ? win.descriptor.id : "", "failed to load:", source);
            }
        }
    }
}
