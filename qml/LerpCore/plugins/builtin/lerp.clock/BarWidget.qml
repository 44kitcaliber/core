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
    // bar.clockHighlightStyle (via the host): "lerp" fills the open item with the accent; "wacos" uses
    // WacOS's clear glass capsule (white 0.24 / 0.55 with a 0.8 px white rim) and keeps the text colour.
    readonly property bool glassHighlight: host ? host.clockHighlightStyle === "wacos" : false
    readonly property bool barDark: root.barPalette ? root.barPalette.dark !== false : true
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
        color: root.calendarOpen && root.glassHighlight
            ? Qt.rgba(1, 1, 1, root.barDark ? 0.24 : 0.55)
            : root.calendarOpen
            ? (root.barPalette && root.barPalette.accent ? root.barPalette.accent : Theme.colors.accent)
            : (clockMa.containsMouse
                ? (root.barPalette && root.barPalette.hover ? root.barPalette.hover : Theme.colors.hover)
                : "transparent")
    }

    Rectangle {
        visible: root.calendarOpen && root.glassHighlight
        anchors.centerIn: parent
        width: parent.width - 3
        height: 23
        radius: 11.5
        color: "transparent"
        border.width: 0.8
        border.color: Qt.rgba(1, 1, 1, root.barDark ? 0.18 : 0.45)
    }

    Text {
        id: label
        anchors.centerIn: parent
        text: root.clockText
        color: root.calendarOpen && !root.glassHighlight ? "#FFFFFF" : (root.barPalette && root.barPalette.fg ? root.barPalette.fg : Theme.colors.text)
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
