import QtQuick

// One reusable entry slot. The consuming surface picks the entry URL for its
// kind and may bind the loaded item to the slot size (fill mode).
Item {
    id: root

    property var descriptor: null
    property string entryUrl: root.descriptor ? (root.descriptor.entryUrl || "") : ""
    property bool fillItem: false
    property var host: null

    readonly property bool ready: loader.status === Loader.Ready
    visible: !!root.descriptor && root.ready
    implicitWidth: loader.item && loader.item.implicitWidth !== undefined ? loader.item.implicitWidth : 0
    implicitHeight: loader.item && loader.item.implicitHeight !== undefined ? loader.item.implicitHeight : 28

    property bool _loadErrorLogged: false

    PluginContext {
        id: ctx
        pluginId: (root.descriptor && root.descriptor.id) || ""
        manifest: root.descriptor ? root.descriptor.manifest : null
        pluginDir: (root.descriptor && root.descriptor.dir) || ""
        _firstParty: root.descriptor ? root.descriptor.trusted === true : false
        host: root.descriptor && root.descriptor.trusted === true ? root.host : null
    }

    Loader {
        id: loader
        source: root.entryUrl
        onLoaded: {
            if (!item)
                return;
            try {
                item.ctx = ctx;
            } catch (error) {
                console.log("[loader] " + (root.descriptor ? root.descriptor.id : "?") + " cannot take ctx:", error);
            }
            if (root.fillItem) {
                if (item.width !== undefined)
                    item.width = Qt.binding(() => root.width);
                if (item.height !== undefined)
                    item.height = Qt.binding(() => root.height);
            }
        }
        onStatusChanged: {
            if (status === Loader.Error && !root._loadErrorLogged) {
                root._loadErrorLogged = true;
                console.log("[loader] " + (root.descriptor ? root.descriptor.id : "?") + " failed to load " + root.entryUrl);
            }
        }
    }
}
