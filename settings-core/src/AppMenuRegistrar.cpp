#include "AppMenuRegistrar.h"

#include <QCoreApplication>
#include <QDBusConnection>
#include <QDBusConnectionInterface>
#include <QDBusMetaType>
#include <QLoggingCategory>

Q_LOGGING_CATEGORY(lcAppMenuRegistrar, "lerp.appmenu.registrar", QtInfoMsg)

namespace {
const QString kService = QStringLiteral("com.canonical.AppMenu.Registrar");
const QString kPath = QStringLiteral("/com/canonical/AppMenu/Registrar");
const QString kRegistrar = QStringLiteral("com.canonical.AppMenu.Registrar");
const QString kLerp = QStringLiteral("org.lerp.AppMenuRegistrar1");

QVariantMap dbusmenu(const AppMenuRegistrarEntry &entry)
{
    return { { QStringLiteral("type"), QStringLiteral("dbusmenu") },
             { QStringLiteral("service"), entry.service },
             { QStringLiteral("path"), entry.path.path() } };
}
}

QDBusArgument &operator<<(QDBusArgument &arg, const AppMenuRegistrarEntry &entry)
{
    arg.beginStructure();
    arg << entry.window << entry.service << entry.path;
    arg.endStructure();
    return arg;
}

const QDBusArgument &operator>>(const QDBusArgument &arg, AppMenuRegistrarEntry &entry)
{
    arg.beginStructure();
    arg >> entry.window >> entry.service >> entry.path;
    arg.endStructure();
    return arg;
}

AppMenuRegistry *AppMenuRegistry::instance()
{
    static AppMenuRegistry *registry = nullptr;
    if (!registry) {
        registry = new AppMenuRegistry();
        registry->setParent(QCoreApplication::instance());
    }
    return registry;
}

void AppMenuRegistry::enable()
{
    if (m_enabled)
        return;
    m_enabled = true;
    claim();
}

AppMenuRegistry::AppMenuRegistry()
    : m_clients(QString(), QDBusConnection::sessionBus(), QDBusServiceWatcher::WatchForUnregistration)
    , m_nameWatcher(kService, QDBusConnection::sessionBus(), QDBusServiceWatcher::WatchForUnregistration)
{
    qDBusRegisterMetaType<AppMenuRegistrarEntry>();
    qDBusRegisterMetaType<QList<AppMenuRegistrarEntry>>();
    connect(&m_clients, &QDBusServiceWatcher::serviceUnregistered, this, &AppMenuRegistry::dropService);
    // Another registrar (or a previous shell) let go of the name: take over.
    connect(&m_nameWatcher, &QDBusServiceWatcher::serviceUnregistered, this, [this] {
        if (m_enabled && !m_owner)
            claim();
    });
}

void AppMenuRegistry::claim()
{
    QDBusConnection bus = QDBusConnection::sessionBus();
    if (!bus.isConnected() || !bus.interface())
        return;
    if (!m_objectRegistered)
        m_objectRegistered = bus.registerVirtualObject(kPath, this);
    const QDBusReply<QDBusConnectionInterface::RegisterServiceReply> reply = bus.interface()->registerService(
        kService, QDBusConnectionInterface::DontQueueService, QDBusConnectionInterface::DontAllowReplacement);
    m_owner = m_objectRegistered && reply.isValid() && reply.value() == QDBusConnectionInterface::ServiceRegistered;
    if (m_owner)
        qCInfo(lcAppMenuRegistrar) << "serving" << kService;
    else
        qCInfo(lcAppMenuRegistrar) << kService << "is taken; leaving it to its owner";
}

void AppMenuRegistry::track(const QString &service)
{
    if (!m_clients.watchedServices().contains(service))
        m_clients.addWatchedService(service);
}

void AppMenuRegistry::bump()
{
    ++m_revision;
    emit changed();
}

void AppMenuRegistry::dropService(const QString &service)
{
    m_clients.removeWatchedService(service);
    QList<uint> gone;
    for (auto it = m_windows.begin(); it != m_windows.end();) {
        if (it->service == service) {
            gone.append(it.key());
            it = m_windows.erase(it);
        } else {
            ++it;
        }
    }
    bool dropped = !gone.isEmpty();
    for (auto it = m_pids.begin(); it != m_pids.end();) {
        if (it->service == service) {
            it = m_pids.erase(it);
            dropped = true;
        } else {
            ++it;
        }
    }
    QDBusConnection bus = QDBusConnection::sessionBus();
    for (uint window : std::as_const(gone)) {
        QDBusMessage signal = QDBusMessage::createSignal(kPath, kRegistrar, QStringLiteral("WindowUnregistered"));
        signal << window;
        bus.send(signal);
    }
    if (dropped)
        bump();
}

QVariantMap AppMenuRegistry::resolve(const QVariantMap &window) const
{
    const QVariantMap appMenu = window.value(QStringLiteral("appMenu")).toMap();
    const QString type = appMenu.value(QStringLiteral("type")).toString();
    const QString service = appMenu.value(QStringLiteral("service")).toString();
    if (!service.isEmpty() && type == QLatin1String("dbusmenu")) {
        const QString path = appMenu.value(QStringLiteral("path")).toString();
        if (!path.isEmpty())
            return { { QStringLiteral("type"), type }, { QStringLiteral("service"), service }, { QStringLiteral("path"), path } };
    }
    if (!service.isEmpty() && type == QLatin1String("gmenu")) {
        const QString menubar = appMenu.value(QStringLiteral("menubarPath")).toString();
        const QString legacy = appMenu.value(QStringLiteral("appMenuPath")).toString();
        // GTK4 reports its application/window paths even without any menu.
        if (!menubar.isEmpty() || !legacy.isEmpty()) {
            return { { QStringLiteral("type"), type },
                     { QStringLiteral("service"), service },
                     { QStringLiteral("menubarPath"), menubar },
                     { QStringLiteral("appMenuPath"), legacy },
                     { QStringLiteral("appId"), appMenu.value(QStringLiteral("appId")).toString() },
                     { QStringLiteral("applicationPath"), appMenu.value(QStringLiteral("applicationPath")).toString() },
                     { QStringLiteral("windowPath"), appMenu.value(QStringLiteral("windowPath")).toString() } };
        }
    }
    const uint xid = window.value(QStringLiteral("xwaylandWindowId")).toUInt();
    if (xid != 0 && m_windows.contains(xid))
        return dbusmenu(m_windows.value(xid));
    const uint pid = window.value(QStringLiteral("pid")).toUInt();
    if (pid != 0 && m_pids.contains(pid))
        return dbusmenu(m_pids.value(pid));
    return {};
}

QString AppMenuRegistry::introspect(const QString &) const
{
    return QStringLiteral(
        "<interface name=\"com.canonical.AppMenu.Registrar\">"
        "<method name=\"RegisterWindow\"><arg name=\"windowId\" type=\"u\" direction=\"in\"/>"
        "<arg name=\"menuObjectPath\" type=\"o\" direction=\"in\"/></method>"
        "<method name=\"UnregisterWindow\"><arg name=\"windowId\" type=\"u\" direction=\"in\"/></method>"
        "<method name=\"GetMenuForWindow\"><arg name=\"windowId\" type=\"u\" direction=\"in\"/>"
        "<arg name=\"service\" type=\"s\" direction=\"out\"/>"
        "<arg name=\"menuObjectPath\" type=\"o\" direction=\"out\"/></method>"
        "<method name=\"GetMenus\"><arg name=\"menus\" type=\"a(uso)\" direction=\"out\"/></method>"
        "<signal name=\"WindowRegistered\"><arg name=\"windowId\" type=\"u\"/>"
        "<arg name=\"service\" type=\"s\"/><arg name=\"menuObjectPath\" type=\"o\"/></signal>"
        "<signal name=\"WindowUnregistered\"><arg name=\"windowId\" type=\"u\"/></signal>"
        "</interface>"
        "<interface name=\"org.lerp.AppMenuRegistrar1\">"
        "<method name=\"RegisterForPid\"><arg name=\"pid\" type=\"u\" direction=\"in\"/>"
        "<arg name=\"menuObjectPath\" type=\"o\" direction=\"in\"/></method>"
        "<method name=\"UnregisterForPid\"><arg name=\"pid\" type=\"u\" direction=\"in\"/></method>"
        "</interface>");
}

bool AppMenuRegistry::handleMessage(const QDBusMessage &message, const QDBusConnection &connection)
{
    const QString iface = message.interface();
    const QString member = message.member();
    const QString signature = message.signature();
    const QList<QVariant> args = message.arguments();
    const QString sender = message.service();
    const bool registrar = iface.isEmpty() || iface == kRegistrar;
    const bool lerp = iface.isEmpty() || iface == kLerp;

    auto reply = [&](const QList<QVariant> &out = {}) {
        connection.send(message.createReply(out));
        return true;
    };
    auto entryFor = [&](uint key) {
        return AppMenuRegistrarEntry{ key, sender, args.at(1).value<QDBusObjectPath>() };
    };

    if (registrar && member == QLatin1String("RegisterWindow") && signature == QLatin1String("uo")) {
        const AppMenuRegistrarEntry entry = entryFor(args.at(0).toUInt());
        m_windows.insert(entry.window, entry);
        track(sender);
        QDBusMessage signal = QDBusMessage::createSignal(kPath, kRegistrar, QStringLiteral("WindowRegistered"));
        signal << entry.window << entry.service << QVariant::fromValue(entry.path);
        connection.send(signal);
        bump();
        return reply();
    }
    if (registrar && member == QLatin1String("UnregisterWindow") && signature == QLatin1String("u")) {
        const uint window = args.at(0).toUInt();
        if (m_windows.value(window).service == sender && m_windows.remove(window)) {
            QDBusMessage signal = QDBusMessage::createSignal(kPath, kRegistrar, QStringLiteral("WindowUnregistered"));
            signal << window;
            connection.send(signal);
            bump();
        }
        return reply();
    }
    if (registrar && member == QLatin1String("GetMenuForWindow") && signature == QLatin1String("u")) {
        const AppMenuRegistrarEntry entry = m_windows.value(args.at(0).toUInt());
        return reply({ entry.service, QVariant::fromValue(entry.service.isEmpty() ? QDBusObjectPath(QStringLiteral("/")) : entry.path) });
    }
    if (registrar && member == QLatin1String("GetMenus") && signature.isEmpty())
        return reply({ QVariant::fromValue(m_windows.values()) });
    if (lerp && member == QLatin1String("RegisterForPid") && signature == QLatin1String("uo")) {
        const AppMenuRegistrarEntry entry = entryFor(args.at(0).toUInt());
        m_pids.insert(entry.window, entry);
        track(sender);
        bump();
        return reply();
    }
    if (lerp && member == QLatin1String("UnregisterForPid") && signature == QLatin1String("u")) {
        const uint pid = args.at(0).toUInt();
        if (m_pids.value(pid).service == sender && m_pids.remove(pid))
            bump();
        return reply();
    }
    return false;
}

AppMenuRegistrar::AppMenuRegistrar(QObject *parent)
    : QObject(parent)
{
    connect(AppMenuRegistry::instance(), &AppMenuRegistry::changed, this, &AppMenuRegistrar::revisionChanged);
}

void AppMenuRegistrar::enable()
{
    AppMenuRegistry::instance()->enable();
}

int AppMenuRegistrar::revision() const
{
    return AppMenuRegistry::instance()->revision();
}

QVariantMap AppMenuRegistrar::resolve(const QVariantMap &window) const
{
    return AppMenuRegistry::instance()->resolve(window);
}
