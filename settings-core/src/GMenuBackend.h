#pragma once

#include "AppMenuModel.h"

#include <QDBusArgument>
#include <QDBusMessage>
#include <QDBusServiceWatcher>
#include <QHash>
#include <QList>
#include <QSet>
#include <QTimer>
#include <QVariantMap>

// GMenuModel client: menus from org.gtk.Menus at menubarPath (and the legacy
// appMenuPath, shown first as `appMenuLabel`), actions from org.gtk.Actions at
// applicationPath ("app."), windowPath ("win.") and menubarPath ("unity.", where
// appmenu-gtk-module exports a GtkMenuBar's actions next to its menu model).
class GMenuBackend : public AppMenuBackend
{
    Q_OBJECT

public:
    struct Paths {
        QString menubar;
        QString appMenu;
        QString appMenuLabel;
        QString application;
        QString window;
    };
    GMenuBackend(const QString &service, const Paths &paths, QObject *parent = nullptr);
    ~GMenuBackend() override;

    void start() override;
    void activate(const QVariant &ref) override;
    // Sets the item's "submenu-action" state to true, which makes appmenu-gtk-module emit
    // GtkMenu::show so lazily filled menus (SWT, Eclipse) build their entries.
    void aboutToShow(const QVariant &ref) override;

    struct Action {
        bool enabled = true;
        bool hasState = false;
        QVariant state;
    };
    using Menus = QHash<quint64, QList<QVariantMap>>;
    using Actions = QHash<QString, Action>;

    static quint64 menuKey(uint group, uint menu) { return (quint64(group) << 32) | menu; }
    // Parses a Start reply / Changed payload into `menus`; returns referenced groups.
    static QSet<uint> readStart(const QDBusArgument &arg, Menus &menus);
    static QSet<uint> readChanged(const QDBusArgument &arg, Menus &menus, const QSet<uint> &subscribed);
    static void readDescriptions(const QDBusArgument &arg, Actions &actions);

private slots:
    void onMenusChanged(const QDBusMessage &message);
    void onActionsChanged(const QDBusMessage &message);

private:
    // One exported GMenuModel; group ids are scoped to its object path.
    struct Source {
        QString path;
        Menus menus;
        QSet<uint> groups;
    };
    void subscribe(Source &source, const QSet<uint> &groups);
    void describe(const QString &prefix, const QString &path);
    void schedulePublish() { m_publishTimer.start(); }
    void publishNow();
    QString pathFor(const QString &prefix) const;
    QStringList prefixesFor(const QString &path) const;
    static void applyActionsChanged(Actions &actions, const QList<QVariant> &args);

    QString m_service;
    Paths m_paths;
    Source m_menubar;
    Source m_appMenu;
    QHash<QString, Actions> m_actions;
    QDBusServiceWatcher m_watcher;
    QTimer m_publishTimer;
};
