#include "DBusMenuBackend.h"

#include <QDBusConnection>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QDBusVariant>
#include <QDateTime>
#include <QLoggingCategory>
#include <QSet>

Q_LOGGING_CATEGORY(lcDBusMenu, "lerp.appmenu.dbusmenu", QtInfoMsg)

namespace {
const QString kInterface = QStringLiteral("com.canonical.dbusmenu");

// QDBusArgument copies share one read cursor, so decode `shortcut` (aas) once on arrival.
QVariantMap normalized(QVariantMap props)
{
    const auto it = props.find(QStringLiteral("shortcut"));
    if (it != props.end() && it->canConvert<QDBusArgument>()) {
        QList<QStringList> chords;
        it->value<QDBusArgument>() >> chords;
        *it = chords.isEmpty() ? QString() : AppMenuText::dbusmenuShortcut(chords.first());
    }
    return props;
}
}

DBusMenuBackend::DBusMenuBackend(const QString &service, const QString &path, QObject *parent)
    : AppMenuBackend(parent)
    , m_service(service)
    , m_path(path)
    , m_watcher(service, QDBusConnection::sessionBus(), QDBusServiceWatcher::WatchForUnregistration)
{
    m_layoutTimer.setSingleShot(true);
    m_layoutTimer.setInterval(30);
    connect(&m_layoutTimer, &QTimer::timeout, this, &DBusMenuBackend::fetchLayout);
    m_publishTimer.setSingleShot(true);
    m_publishTimer.setInterval(0);
    connect(&m_publishTimer, &QTimer::timeout, this, &DBusMenuBackend::publishNow);
    connect(&m_watcher, &QDBusServiceWatcher::serviceUnregistered, this, [this] {
        m_entries.clear();
        publishNow();
    });
}

void DBusMenuBackend::start()
{
    QDBusConnection bus = QDBusConnection::sessionBus();
    bus.connect(m_service, m_path, kInterface, QStringLiteral("LayoutUpdated"),
                this, SLOT(onLayoutUpdated(QDBusMessage)));
    bus.connect(m_service, m_path, kInterface, QStringLiteral("ItemsPropertiesUpdated"),
                this, SLOT(onItemsPropertiesUpdated(QDBusMessage)));
    fetchLayout();
}

QDBusMessage DBusMenuBackend::call(const QString &method) const
{
    return QDBusMessage::createMethodCall(m_service, m_path, kInterface, method);
}

int DBusMenuBackend::readLayout(const QDBusArgument &arg, QHash<int, Entry> &out, int depth)
{
    int id = 0;
    Entry entry;
    arg.beginStructure();
    arg >> id >> entry.props;
    entry.props = normalized(entry.props);
    arg.beginArray();
    while (!arg.atEnd()) {
        QDBusVariant child;
        arg >> child;
        if (depth < kMaxDepth)
            entry.children.append(readLayout(child.variant().value<QDBusArgument>(), out, depth + 1));
    }
    arg.endArray();
    arg.endStructure();
    out.insert(id, entry);
    return id;
}

namespace {
// `budget` caps the whole tree too: shared (non-cyclic) children could still fan out exponentially.
AppMenuNode buildNode(int id, const QHash<int, DBusMenuBackend::Entry> &entries, QSet<int> &ancestors, int depth, int &budget)
{
    --budget;
    AppMenuNode node;
    node.key = QString::number(id);
    node.ref = id;
    const DBusMenuBackend::Entry entry = entries.value(id);
    const QVariantMap &p = entry.props;
    node.separator = p.value(QStringLiteral("type")).toString() == QLatin1String("separator");
    node.label = AppMenuText::stripMnemonic(p.value(QStringLiteral("label")).toString(), &node.mnemonicIndex);
    node.enabled = p.value(QStringLiteral("enabled"), true).toBool();
    node.visible = p.value(QStringLiteral("visible"), true).toBool();
    node.iconName = p.value(QStringLiteral("icon-name")).toString();
    const QString toggle = p.value(QStringLiteral("toggle-type")).toString();
    if (toggle == QLatin1String("checkmark") || toggle == QLatin1String("radio")) {
        node.toggleType = toggle;
        const int state = p.value(QStringLiteral("toggle-state"), 0).toInt();
        node.toggleState = state == 1 ? 1 : (state == 0 ? 0 : -1);
    }
    node.shortcut = p.value(QStringLiteral("shortcut")).toString();
    if (depth < DBusMenuBackend::kMaxDepth) {
        ancestors.insert(id);
        for (int child : entry.children) {
            if (budget > 0 && entries.contains(child) && !ancestors.contains(child))
                node.children.append(buildNode(child, entries, ancestors, depth + 1, budget));
        }
        ancestors.remove(id);
    }
    node.submenu = p.value(QStringLiteral("children-display")).toString() == QLatin1String("submenu")
        || !node.children.isEmpty();
    return node;
}
}

AppMenuNode DBusMenuBackend::toNode(int id, const QHash<int, Entry> &entries)
{
    QSet<int> ancestors;
    int budget = kMaxNodes;
    return buildNode(id, entries, ancestors, 0, budget);
}

void DBusMenuBackend::fetchLayout()
{
    if (m_fetching) {
        m_refetch = true;
        return;
    }
    m_fetching = true;
    QDBusMessage message = call(QStringLiteral("GetLayout"));
    message << 0 << -1 << QStringList();
    auto *watcher = new QDBusPendingCallWatcher(QDBusConnection::sessionBus().asyncCall(message), this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [this](QDBusPendingCallWatcher *w) {
        w->deleteLater();
        m_fetching = false;
        const QDBusMessage reply = w->reply();
        if (reply.type() != QDBusMessage::ReplyMessage || reply.arguments().size() < 2) {
            qCInfo(lcDBusMenu) << "GetLayout failed for" << m_service << m_path << reply.errorMessage();
            m_entries.clear();
        } else {
            QHash<int, Entry> entries;
            readLayout(reply.arguments().at(1).value<QDBusArgument>(), entries);
            m_entries = entries;
        }
        publishNow();
        if (m_refetch) {
            m_refetch = false;
            fetchLayout();
        }
    });
}

void DBusMenuBackend::publishNow()
{
    m_publishTimer.stop();
    if (!publish)
        return;
    QList<AppMenuNode> roots;
    if (m_entries.contains(0))
        roots = toNode(0, m_entries).children;
    publish(roots);
}

void DBusMenuBackend::onLayoutUpdated(const QDBusMessage &)
{
    m_layoutTimer.start();
}

void DBusMenuBackend::mergeProperties(const QDBusArgument &arg, bool replace)
{
    arg.beginArray();
    while (!arg.atEnd()) {
        int id = 0;
        QVariantMap props;
        arg.beginStructure();
        arg >> id >> props;
        arg.endStructure();
        props = normalized(props);
        auto it = m_entries.find(id);
        if (it == m_entries.end())
            continue;
        if (replace) {
            it->props = props;
        } else {
            for (auto p = props.constBegin(); p != props.constEnd(); ++p)
                it->props.insert(p.key(), p.value());
        }
    }
    arg.endArray();
}

void DBusMenuBackend::onItemsPropertiesUpdated(const QDBusMessage &message)
{
    const QList<QVariant> args = message.arguments();
    if (args.size() < 2)
        return;
    mergeProperties(args.at(0).value<QDBusArgument>(), false);
    const QDBusArgument removed = args.at(1).value<QDBusArgument>();
    removed.beginArray();
    while (!removed.atEnd()) {
        int id = 0;
        QStringList keys;
        removed.beginStructure();
        removed >> id >> keys;
        removed.endStructure();
        auto it = m_entries.find(id);
        if (it == m_entries.end())
            continue;
        for (const QString &key : std::as_const(keys))
            it->props.remove(key);
    }
    removed.endArray();
    m_publishTimer.start();
}

void DBusMenuBackend::activate(const QVariant &ref)
{
    QDBusMessage message = call(QStringLiteral("Event"));
    message << ref.toInt() << QStringLiteral("clicked") << QVariant::fromValue(QDBusVariant(0))
            << uint(QDateTime::currentSecsSinceEpoch());
    QDBusConnection::sessionBus().call(message, QDBus::NoBlock);
}

void DBusMenuBackend::aboutToShow(const QVariant &ref)
{
    const int id = ref.toInt();
    QDBusMessage message = call(QStringLiteral("AboutToShow"));
    message << id;
    auto *watcher = new QDBusPendingCallWatcher(QDBusConnection::sessionBus().asyncCall(message), this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [this, id](QDBusPendingCallWatcher *w) {
        w->deleteLater();
        const QDBusPendingReply<bool> reply = *w;
        if (reply.isValid() && reply.value()) {
            fetchLayout();
            return;
        }
        // No relayout needed; refresh enabled/checked state of the entries about to be shown.
        const QList<int> children = m_entries.value(id).children;
        if (children.isEmpty())
            return;
        QDBusMessage props = call(QStringLiteral("GetGroupProperties"));
        props << QVariant::fromValue(children) << QStringList();
        auto *pw = new QDBusPendingCallWatcher(QDBusConnection::sessionBus().asyncCall(props), this);
        connect(pw, &QDBusPendingCallWatcher::finished, this, [this](QDBusPendingCallWatcher *p) {
            p->deleteLater();
            const QDBusMessage r = p->reply();
            if (r.type() != QDBusMessage::ReplyMessage || r.arguments().isEmpty())
                return;
            mergeProperties(r.arguments().at(0).value<QDBusArgument>(), true);
            m_publishTimer.start();
        });
    });
}
