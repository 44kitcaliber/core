import QtQuick

// Keeps every enabled ipc entry mounted for the shell's lifetime. Entries declare
// their own IpcHandler targets; this file only supplies the context.
Item {
    id: host
    visible: false

    Repeater {
        model: Plugins.ipcPlugins
        delegate: Item {
            id: entry
            required property var modelData
            readonly property var descriptor: entry.modelData
            visible: false

            PluginContext {
                id: ctx
                pluginId: (entry.descriptor && entry.descriptor.id) || ""
                manifest: entry.descriptor ? entry.descriptor.manifest : null
                pluginDir: (entry.descriptor && entry.descriptor.dir) || ""
                _firstParty: entry.descriptor ? entry.descriptor.trusted === true : false
            }

            Loader {
                id: loader
                active: true
                source: entry.descriptor ? (entry.descriptor.ipcEntryUrl || "") : ""
                onLoaded: {
                    if (!item)
                        return;
                    try {
                        item.ctx = ctx;
                    } catch (error) {
                        console.log("[ipc] " + (entry.descriptor ? entry.descriptor.id : "?") + " cannot take ctx:", error);
                    }
                }
                onStatusChanged: if (status === Loader.Error) console.log("[ipc] " + (entry.descriptor ? entry.descriptor.id : "?") + " failed to load");
            }
        }
    }
}
