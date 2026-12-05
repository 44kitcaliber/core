#pragma once

#include "AppMenuModel.h"

#include <QDBusArgument>
#include <QDBusMessage>
#include <QDBusServiceWatcher>
#include <QHash>
#include <QList>
#include <QTimer>
#include <QVariantMap>

// com.canonical.dbusmenu client (Qt/KDE appmenu, XWayland registrar, bridges).
class DBusMenuBackend : public AppMenuBackend
{
    Q_OBJECT

public:
    DBusMenuBackend(const QString &service, const QString &path, QObject *parent = nullptr);

    void start() override;
    void activate(const QVariant &ref) override;
    void aboutToShow(const QVariant &ref) override;

    struct Entry {
        QVariantMap props;
        QList<int> children;
    };
    // Reads one GetLayout (ia{sv}av) node and its descendants into `out`; returns its id.
    static int readLayout(const QDBusArgument &arg, QHash<int, Entry> &out);
    static AppMenuNode toNode(int id, const QHash<int, Entry> &entries);

private slots:
    void onLayoutUpdated(const QDBusMessage &message);
    void onItemsPropertiesUpdated(const QDBusMessage &message);

private:
    QDBusMessage call(const QString &method) const;
    void fetchLayout();
    void publishNow();
    void mergeProperties(const QDBusArgument &arg, bool replace);

    QString m_service;
    QString m_path;
    QHash<int, Entry> m_entries;
    QDBusServiceWatcher m_watcher;
    QTimer m_layoutTimer;
    QTimer m_publishTimer;
    bool m_fetching = false;
    bool m_refetch = false;
};
