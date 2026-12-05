#pragma once

#include <QHash>
#include <QList>
#include <QObject>
#include <QPointer>
#include <QQmlListProperty>
#include <QString>
#include <QTimer>
#include <QVariant>
#include <QtQml/qqmlregistration.h>

#include <functional>

// Backend-neutral snapshot of one menu entry; AppMenuModel reconciles these
// into long-lived AppMenuItem objects keyed by `key`.
struct AppMenuNode
{
    QString key;
    QString label;
    int mnemonicIndex = -1;
    bool enabled = true;
    bool visible = true;
    bool separator = false;
    QString toggleType = QStringLiteral("none");
    int toggleState = 0;
    QString shortcut;
    QString iconName;
    bool submenu = false;
    QVariant ref;
    QList<AppMenuNode> children;
};

namespace AppMenuText {
// Strips `_` mnemonics (`__` is a literal underscore); `mnemonicIndex` gets the
// index of the mnemonic character in the stripped label, or -1.
QString stripMnemonic(const QString &raw, int *mnemonicIndex);
// DBusMenu `shortcut` (aas) first chord, e.g. {"Control","Shift","s"} -> "⌃⇧S" (Alt stays "Alt+").
QString dbusmenuShortcut(const QStringList &keys);
// GTK accelerator string, e.g. "<Primary><Shift>s" -> "Ctrl+Shift+S".
QString gtkAccel(const QString &accel);
}

class AppMenuBackend : public QObject
{
    Q_OBJECT

public:
    using QObject::QObject;
    std::function<void(const QList<AppMenuNode> &)> publish;

    virtual void start() = 0;
    virtual void activate(const QVariant &ref) = 0;
    virtual void aboutToShow(const QVariant &ref) = 0;
};

class AppMenuModel;

class AppMenuItem : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("AppMenuItem is created by AppMenuModel")
    Q_PROPERTY(QString label READ label NOTIFY changed)
    Q_PROPERTY(int mnemonicIndex READ mnemonicIndex NOTIFY changed)
    Q_PROPERTY(bool enabled READ isEnabled NOTIFY changed)
    Q_PROPERTY(bool visible READ isVisible NOTIFY changed)
    Q_PROPERTY(bool separator READ isSeparator NOTIFY changed)
    Q_PROPERTY(QString toggleType READ toggleType NOTIFY changed)
    Q_PROPERTY(int toggleState READ toggleState NOTIFY changed)
    Q_PROPERTY(QString shortcut READ shortcut NOTIFY changed)
    Q_PROPERTY(QString iconName READ iconName NOTIFY changed)
    // True for submenus, including ones whose entries load on aboutToShow().
    Q_PROPERTY(bool hasChildren READ hasChildren NOTIFY changed)
    Q_PROPERTY(QQmlListProperty<AppMenuItem> children READ childList NOTIFY childrenChanged)
    Q_PROPERTY(int count READ count NOTIFY childrenChanged)

public:
    AppMenuItem(AppMenuModel *model, QObject *parent);

    QString label() const { return m_node.label; }
    int mnemonicIndex() const { return m_node.mnemonicIndex; }
    bool isEnabled() const { return m_node.enabled; }
    bool isVisible() const { return m_node.visible; }
    bool isSeparator() const { return m_node.separator; }
    QString toggleType() const { return m_node.toggleType; }
    int toggleState() const { return m_node.toggleState; }
    QString shortcut() const { return m_node.shortcut; }
    QString iconName() const { return m_node.iconName; }
    bool hasChildren() const { return m_node.submenu || !m_children.isEmpty(); }
    QQmlListProperty<AppMenuItem> childList();
    int count() const { return int(m_children.size()); }
    const QList<AppMenuItem *> &childItems() const { return m_children; }
    QVariant ref() const { return m_node.ref; }
    QString key() const { return m_node.key; }

    Q_INVOKABLE void activate();
    Q_INVOKABLE void aboutToShow();

    // Returns true when the visible state changed.
    bool assign(const AppMenuNode &node);
    bool setChildItems(const QList<AppMenuItem *> &children);

signals:
    void changed();
    void childrenChanged();

private:
    QPointer<AppMenuModel> m_model;
    AppMenuNode m_node;
    QList<AppMenuItem *> m_children;
};

// LerpSystem.AppMenuModel: an application's menu bar read over D-Bus.
// type "dbusmenu" uses service + path (com.canonical.dbusmenu); type "gmenu"
// uses service + menubarPath and/or the legacy appMenuPath (org.gtk.Menus) with
// actions on applicationPath ("app.") and windowPath ("win."). The app menu
// becomes the first top-level entry, titled after the last part of appId.
class AppMenuModel : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(QString type READ type WRITE setType NOTIFY sourceChanged)
    Q_PROPERTY(QString service READ service WRITE setService NOTIFY sourceChanged)
    Q_PROPERTY(QString path READ path WRITE setPath NOTIFY sourceChanged)
    Q_PROPERTY(QString menubarPath READ menubarPath WRITE setMenubarPath NOTIFY sourceChanged)
    Q_PROPERTY(QString appMenuPath READ appMenuPath WRITE setAppMenuPath NOTIFY sourceChanged)
    Q_PROPERTY(QString appId READ appId WRITE setAppId NOTIFY sourceChanged)
    Q_PROPERTY(QString applicationPath READ applicationPath WRITE setApplicationPath NOTIFY sourceChanged)
    Q_PROPERTY(QString windowPath READ windowPath WRITE setWindowPath NOTIFY sourceChanged)
    Q_PROPERTY(QQmlListProperty<AppMenuItem> items READ itemList NOTIFY itemsChanged)
    Q_PROPERTY(int count READ count NOTIFY itemsChanged)
    // Bumped on every structural or property change anywhere in the tree.
    Q_PROPERTY(int revision READ revision NOTIFY revisionChanged)

public:
    explicit AppMenuModel(QObject *parent = nullptr);
    ~AppMenuModel() override;

    QString type() const { return m_type; }
    QString service() const { return m_service; }
    QString path() const { return m_path; }
    QString menubarPath() const { return m_menubarPath; }
    QString appMenuPath() const { return m_appMenuPath; }
    QString appId() const { return m_appId; }
    QString applicationPath() const { return m_applicationPath; }
    QString windowPath() const { return m_windowPath; }
    void setType(const QString &value) { setSource(m_type, value); }
    void setService(const QString &value) { setSource(m_service, value); }
    void setPath(const QString &value) { setSource(m_path, value); }
    void setMenubarPath(const QString &value) { setSource(m_menubarPath, value); }
    void setAppMenuPath(const QString &value) { setSource(m_appMenuPath, value); }
    void setAppId(const QString &value) { setSource(m_appId, value); }
    void setApplicationPath(const QString &value) { setSource(m_applicationPath, value); }
    void setWindowPath(const QString &value) { setSource(m_windowPath, value); }

    QQmlListProperty<AppMenuItem> itemList();
    int count() const { return int(m_roots.size()); }
    const QList<AppMenuItem *> &items() const { return m_roots; }
    int revision() const { return m_revision; }

    void activateItem(AppMenuItem *item);
    void aboutToShowItem(AppMenuItem *item);

signals:
    void sourceChanged();
    void itemsChanged();
    void revisionChanged();

private:
    void setSource(QString &field, const QString &value);
    void reconnect();
    void apply(const QList<AppMenuNode> &roots);
    QList<AppMenuItem *> reconcile(const QList<AppMenuNode> &nodes, QObject *parent,
                                   QHash<QString, AppMenuItem *> &old, bool *changed);
    void collect(const QList<AppMenuItem *> &items, QHash<QString, AppMenuItem *> &into) const;

    QString m_type;
    QString m_service;
    QString m_path;
    QString m_menubarPath;
    QString m_appMenuPath;
    QString m_appId;
    QString m_applicationPath;
    QString m_windowPath;
    QTimer m_reconnect;
    AppMenuBackend *m_backend = nullptr;
    QList<AppMenuItem *> m_roots;
    int m_revision = 0;
};
