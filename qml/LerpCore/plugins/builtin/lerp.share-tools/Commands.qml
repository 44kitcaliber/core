import QtQuick
import LerpCore

Item {
    id: entry
    property var ctx: null

    function commands() {
        return [
            { id: "region", title: "Share a screen region", subtitle: "Select an area and copy it as a PNG", icon: "photo",
              run: () => AppHelpers.runTool("lerp-share", ["screenshot", "region"]) },
            { id: "window", title: "Share the focused window", subtitle: "Copy a PNG of the active window", icon: "photo",
              run: () => AppHelpers.runTool("lerp-share", ["screenshot", "window"]) },
            { id: "screen", title: "Share the whole screen", subtitle: "Copy a PNG of the current output", icon: "monitor",
              run: () => AppHelpers.runTool("lerp-share", ["screenshot", "screen"]) }
        ];
    }
}
