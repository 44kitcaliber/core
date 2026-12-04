import QtQuick
import Quickshell
import UI
import "../../../lib/I18n.js" as I18n

Item {
    id: root

    property var ctx: null

    readonly property var host: ctx && ctx.host ? ctx.host : null
    readonly property var barPalette: host && host.barPalette ? host.barPalette : null
    readonly property bool use24h: host ? !!host.use24h : false
    readonly property bool showDate: host ? !!host.showDate : false
    readonly property bool showSeconds: host ? !!host.showSeconds : false
    readonly property bool calendarOpen: host ? (!!host.notificationsOpen || !!host.calendarOpen) : false
    property string customFormat: ""

    function refreshFormat() {
        const val = ctx && typeof ctx.getSetting === "function" ? ctx.getSetting("format") : "";
        customFormat = val ? String(val) : "";
    }

    Component.onCompleted: refreshFormat()
    onCtxChanged: refreshFormat()

    Connections {
        target: root.ctx && root.ctx.settings ? root.ctx.settings : null
        function onGenerationChanged() { root.refreshFormat(); }
    }

    readonly property bool needsSeconds: customFormat.length > 0
        ? /[sS]/.test(customFormat)
        : showSeconds

    readonly property string clockText: {
        const d = clock.date;
        if (customFormat.length > 0)
            return Qt.formatDateTime(d, customFormat);
        const timeFmt = use24h
            ? (showSeconds ? "HH:mm:ss" : "HH:mm")
            : (showSeconds ? "h:mm:ss ap" : "h:mm ap");
        const timeStr = Qt.formatDateTime(d, timeFmt);
        return showDate
            ? I18n.locale().toString(d, "ddd d MMM") + "  " + timeStr
            : timeStr;
    }

    implicitWidth: Math.ceil(label.implicitWidth) + 16
    implicitHeight: 30

    Accessible.role: Accessible.StaticText
    Accessible.name: clockText

    SystemClock {
        id: clock
        precision: root.needsSeconds ? SystemClock.Seconds : SystemClock.Minutes
    }

    Rectangle {
        anchors.centerIn: parent
        width: parent.width - 2
        height: 24
        radius: 12
        color: root.calendarOpen
            ? (root.barPalette && root.barPalette.accent ? root.barPalette.accent : Theme.colors.accent)
            : (clockMa.containsMouse
                ? (root.barPalette && root.barPalette.hover ? root.barPalette.hover : Theme.colors.hover)
                : "transparent")
    }

    Text {
        id: label
        anchors.centerIn: parent
        text: root.clockText
        color: root.calendarOpen ? "#FFFFFF" : (root.barPalette && root.barPalette.fg ? root.barPalette.fg : Theme.colors.text)
        opacity: 1.0
        font.family: Theme.fontForWeight(Font.Normal, root.barPalette && root.barPalette.fam ? root.barPalette.fam : Theme.fontFamily)
        font.pixelSize: 13
        font.weight: Font.Normal
        font.kerning: true
        renderType: Text.NativeRendering
        verticalAlignment: Text.AlignVCenter
    }

    MouseArea {
        id: clockMa
        anchors.fill: parent
        hoverEnabled: true
        onClicked: if (root.ctx) {
            if (typeof root.ctx.openNotifications === "function") root.ctx.openNotifications();
            else root.ctx.openCalendar();
        }
    }
}
