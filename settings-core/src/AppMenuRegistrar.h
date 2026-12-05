#pragma once

#include <QDBusArgument>
#include <QDBusObjectPath>
#include <QDBusServiceWatcher>
#include <QDBusVirtualObject>
#include <QHash>
#include <QList>
#include <QObject>
#include <QString>
#include <QVariantMap>
#include <QtQml/qqmlregistration.h>

struct AppMenuRegistrarEntry {
    uint window = 0;
    QString service;
    QDBusObjectPath path;
};
Q_DECLARE_METATYPE(AppMenuRegistrarEntry)
QDBusArgument &operator<<(QDBusArgument &arg, const AppMenuRegistrarEntry &entry);
const QDBusArgument &operator>>(const QDBusArgument &arg, AppMenuRegistrarEntry &entry);

// Process-wide com.canonical.AppMenu.Registrar + org.lerp.AppMenuRegistrar1 at
// /com/canonical/AppMenu/Registrar. It outlives QML engines so a shell reload
// keeps the bus name and the registrations clients will not repeat.
// Qt and Electron hide their in-window menu bars once the name is owned, so it
// is claimed only after enable(), i.e. once the compositor reports menus.
class AppMenuRegistry : public QDBusVirtualObject
{
    Q_OBJECT

public:
    static AppMenuRegistry *instance();

    // Claims the name now (when free) or as soon as its owner leaves.
    void enable();
    bool ownsName() const { return m_owner; }
    int revision() const { return m_revision; }
    // Menu for a `hyprctl activewindow -j` object: the compositor's appMenu,
    // then the registrar entry for xwaylandWindowId, then the one for pid.
    QVariantMap resolve(const QVariantMap &window) const;

    QString introspect(const QString &path) const override;
    bool handleMessage(const QDBusMessage &message, const QDBusConnection &connection) override;

signals:
    void changed();

private:
    AppMenuRegistry();
    void claim();
    void track(const QString &service);
    void dropService(const QString &service);
    void bump();

    QHash<uint, AppMenuRegistrarEntry> m_windows;
    QHash<uint, AppMenuRegistrarEntry> m_pids;
    QDBusServiceWatcher m_clients;
    QDBusServiceWatcher m_nameWatcher;
    bool m_objectRegistered = false;
    bool m_enabled = false;
    bool m_owner = false;
    int m_revision = 0;
};

// LerpSystem.AppMenuRegistrar: QML view of AppMenuRegistry.
class AppMenuRegistrar : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON
    Q_PROPERTY(int revision READ revision NOTIFY revisionChanged)

public:
    explicit AppMenuRegistrar(QObject *parent = nullptr);

    int revision() const;
    // Call once the compositor is known to report appMenu/xwaylandWindowId.
    Q_INVOKABLE void enable();
    // Flat map {type, service, path} or {type, service, menubarPath, appMenuPath,
    // appId, applicationPath, windowPath}; empty when the window has no menu.
    Q_INVOKABLE QVariantMap resolve(const QVariantMap &window) const;

signals:
    void revisionChanged();
};
