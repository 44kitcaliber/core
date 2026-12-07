pragma Singleton
import QtQuick

QtObject {
    id: root

    readonly property string fallbackId: "classic"
    property string variantsBaseUrl: ""
    readonly property string variantId: (Settings.appearance && Settings.appearance.variant) ? String(Settings.appearance.variant) : root.fallbackId
    readonly property bool classic: root.variantId !== "lerp"
    readonly property bool lerp: root.variantId === "lerp"

    property var pack: null
    property Component packComponent: null
    property string packId: ""
    property string loadError: ""
    readonly property bool fellBack: root.packId !== "" && root.packId !== root.variantId

    readonly property bool designPending: root.pack ? root.pack.designPending === true : root.lerp
    readonly property string name: (root.pack && root.pack.name) ? String(root.pack.name) : (root.classic ? "Lerp Classic" : "Lerp")

    readonly property var tokens: (root.pack && root.pack.tokens) ? root.pack.tokens : ({})
    readonly property var chrome: root.tokens.chrome || ({})
    readonly property var defaults: root.tokens.defaults || ({})
    readonly property var surfaces: (root.pack && root.pack.surfaces) ? root.pack.surfaces : ({})

    function token(key, fallback) {
        var v = root.tokens[key];
        return v === undefined ? fallback : v;
    }

    function packUrl(variantId) {
        return root.variantsBaseUrl !== "" ? (root.variantsBaseUrl + "/" + variantId + "/Variant.qml") : Qt.resolvedUrl("../variants/" + variantId + "/Variant.qml");
    }

    function loadPack() {
        var wanted = root.variantId;
        var loadedId = wanted;
        var component = Qt.createComponent(root.packUrl(wanted));
        if (!component || component.status === Component.Error) {
            if (component) component.destroy();
            if (wanted === root.fallbackId) {
                root.loadError = "no variant pack for " + wanted;
                return;
            }
            loadedId = root.fallbackId;
            component = Qt.createComponent(root.packUrl(loadedId));
            if (!component || component.status === Component.Error) {
                if (component) component.destroy();
                root.loadError = "no variant pack for " + wanted + " or " + loadedId;
                return;
            }
        }
        // Instantiate first so a failed swap keeps the mounted pack intact.
        var object = component.createObject(root);
        if (!object) {
            component.destroy();
            root.loadError = "variant pack failed to instantiate: " + loadedId;
            return;
        }
        // Destroy the old Component too; dropping only the object leaks one per switch.
        if (root.pack) root.pack.destroy();
        if (root.packComponent) root.packComponent.destroy();
        root.packComponent = component;
        root.pack = object;
        root.packId = loadedId;
        root.loadError = "";
    }

    onVariantIdChanged: root.loadPack()
    Component.onCompleted: root.loadPack()
}
