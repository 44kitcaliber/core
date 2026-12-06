#include "GMenuBackend.h"

#include <QDBusConnection>
#include <QDBusPendingCallWatcher>
#include <QDBusSignature>
#include <QDBusVariant>
#include <QLoggingCategory>

Q_LOGGING_CATEGORY(lcGMenu, "lerp.appmenu.gmenu", QtInfoMsg)

namespace {
const QString kMenus = QStringLiteral("org.gtk.Menus");
const QString kActions = QStringLiteral("org.gtk.Actions");
const QString kSection = QStringLiteral(":section");
const QString kSubmenu = QStringLiteral(":submenu");
// Guards against menus that (mistakenly) contain themselves.
constexpr int kMaxDepth = 16;

// QDBusArgument copies share one read cursor, so decode (uu) links once on arrival.
void readItems(const QDBusArgument &arg, QList<QVariantMap> &items, QSet<uint> &groups)
{
    arg >> items;
    for (QVariantMap &item : items) {
        for (const QString &link : { kSection, kSubmenu }) {
            const auto it = item.find(link);
            if (it == item.end())
                continue;
            if (!it->canConvert<QDBusArgument>()) {
                item.erase(it);
                continue;
            }
            uint group = 0, menu = 0;
            const QDBusArgument ref = it->value<QDBusArgument>();
            ref.beginStructure();
            ref >> group >> menu;
            ref.endStructure();
            *it = QVariant::fromValue(GMenuBackend::menuKey(group, menu));
            groups.insert(group);
        }
    }
}

GMenuBackend::Action readAction(const QDBusArgument &arg)
{
    GMenuBackend::Action action;
    QDBusSignature parameterType;
    arg.beginStructure();
    arg >> action.enabled >> parameterType;
    arg.beginArray();
    while (!arg.atEnd()) {
        QDBusVariant state;
        arg >> state;
        action.state = state.variant();
        action.hasState = true;
    }
    arg.endArray();
    arg.endStructure();
    return action;
}

struct Builder {
    const GMenuBackend::Menus &menus;
    const QHash<QString, GMenuBackend::Actions> &actions;
    QString keyPrefix;
    // Menus may reference each other in cycles; the depth cap alone still lets them fan out exponentially.
    mutable int budget = 4096;

    const GMenuBackend::Action *action(const QString &full) const
    {
        const qsizetype dot = full.indexOf(QLatin1Char('.'));
        if (dot <= 0)
            return nullptr;
        const auto group = actions.constFind(full.left(dot));
        if (group == actions.constEnd())
            return nullptr;
        const auto it = group->constFind(full.mid(dot + 1));
        return it == group->constEnd() ? nullptr : &it.value();
    }

    AppMenuNode separator(const QString &key) const
    {
        AppMenuNode node;
        node.key = key;
        node.separator = true;
        node.enabled = false;
        return node;
    }

    AppMenuNode entry(const QVariantMap &item, const QString &key, int depth) const
    {
        AppMenuNode node;
        node.key = key;
        node.label = AppMenuText::stripMnemonic(item.value(QStringLiteral("label")).toString(), &node.mnemonicIndex);
        node.shortcut = AppMenuText::gtkAccel(item.value(QStringLiteral("accel")).toString());

        const QString name = item.value(QStringLiteral("action")).toString();
        const bool hasTarget = item.contains(QStringLiteral("target"));
        const QVariant target = item.value(QStringLiteral("target"));
        const GMenuBackend::Action *act = name.isEmpty() ? nullptr : action(name);

        if (item.contains(kSubmenu)) {
            node.submenu = true;
            node.children = items(item.value(kSubmenu).toULongLong(), depth + 1);
            node.enabled = name.isEmpty() || (act && act->enabled);
        } else {
            node.enabled = act && act->enabled;
        }
        if (act && act->hasState) {
            if (!hasTarget && act->state.typeId() == QMetaType::Bool) {
                node.toggleType = QStringLiteral("checkmark");
                node.toggleState = act->state.toBool() ? 1 : 0;
            } else if (hasTarget) {
                node.toggleType = QStringLiteral("radio");
                node.toggleState = act->state == target ? 1 : 0;
            }
        }
        const QString hiddenWhen = item.value(QStringLiteral("hidden-when")).toString();
        if (hiddenWhen == QLatin1String("action-missing"))
            node.visible = act != nullptr;
        else if (hiddenWhen == QLatin1String("action-disabled"))
            node.visible = act && act->enabled;
        else if (hiddenWhen == QLatin1String("macos-menubar"))
            node.visible = false;

        QVariantMap ref;
        if (!name.isEmpty()) {
            ref.insert(QStringLiteral("action"), name);
            if (hasTarget)
                ref.insert(QStringLiteral("target"), target);
        }
        const QString submenuAction = item.value(QStringLiteral("submenu-action")).toString();
        if (node.submenu && !submenuAction.isEmpty())
            ref.insert(QStringLiteral("submenuAction"), submenuAction);
        if (!ref.isEmpty())
            node.ref = ref;
        return node;
    }

    // Flattens sections GTK-style: separators between non-empty sections, labels as headers.
    QList<AppMenuNode> items(quint64 menuKey, int depth) const
    {
        QList<AppMenuNode> out;
        if (depth > kMaxDepth || budget <= 0)
            return out;
        const QList<QVariantMap> source = menus.value(menuKey);
        const QString prefix = keyPrefix + QStringLiteral("%1:%2:").arg(menuKey >> 32).arg(menuKey & 0xffffffffu);
        bool pendingSeparator = false;
        for (qsizetype i = 0; i < source.size(); ++i) {
            if (--budget < 0)
                break;
            const QVariantMap &item = source.at(i);
            const QString key = prefix + QString::number(i);
            if (!item.contains(kSection)) {
                if (pendingSeparator)
                    out.append(separator(key + QStringLiteral(":sep")));
                pendingSeparator = false;
                out.append(entry(item, key, depth));
                continue;
            }
            QList<AppMenuNode> section = items(item.value(kSection).toULongLong(), depth + 1);
            const QString label = item.value(QStringLiteral("label")).toString();
            if (!label.isEmpty()) {
                AppMenuNode header;
                header.key = key + QStringLiteral(":label");
                header.label = AppMenuText::stripMnemonic(label, &header.mnemonicIndex);
                header.enabled = false;
                section.prepend(header);
            }
            if (section.isEmpty())
                continue;
            if (!out.isEmpty())
                out.append(separator(key + QStringLiteral(":sep")));
            out.append(section);
            pendingSeparator = true;
        }
        return out;
    }
};
}

GMenuBackend::GMenuBackend(const QString &service, const Paths &paths, QObject *parent)
    : AppMenuBackend(parent)
    , m_service(service)
    , m_paths(paths)
    , m_watcher(service, QDBusConnection::sessionBus(), QDBusServiceWatcher::WatchForUnregistration)
{
    m_publishTimer.setSingleShot(true);
    m_publishTimer.setInterval(0);
    connect(&m_publishTimer, &QTimer::timeout, this, &GMenuBackend::publishNow);
    m_menubar.path = paths.menubar;
    m_appMenu.path = paths.appMenu;
    connect(&m_watcher, &QDBusServiceWatcher::serviceUnregistered, this, [this] {
        for (Source *source : { &m_menubar, &m_appMenu }) {
            source->menus.clear();
            source->groups.clear();
        }
        m_actions.clear();
        publishNow();
    });
}

GMenuBackend::~GMenuBackend()
{
    // The exporter keeps per-subscriber state until End or disconnect, and the
    // shell's bus connection outlives this window's menu.
    for (const Source *source : { &m_menubar, &m_appMenu }) {
        if (source->groups.isEmpty())
            continue;
        QDBusMessage end = QDBusMessage::createMethodCall(m_service, source->path, kMenus, QStringLiteral("End"));
        end << QVariant::fromValue(QList<uint>(source->groups.cbegin(), source->groups.cend()));
        QDBusConnection::sessionBus().call(end, QDBus::NoBlock);
    }
}

QString GMenuBackend::pathFor(const QString &prefix) const
{
    if (prefix == QLatin1String("app"))
        return m_paths.application;
    if (prefix == QLatin1String("win"))
        return m_paths.window;
    if (prefix == QLatin1String("unity"))
        return m_paths.menubar;
    return {};
}

QStringList GMenuBackend::prefixesFor(const QString &path) const
{
    QStringList out;
    for (const QString &prefix : { QStringLiteral("app"), QStringLiteral("win"), QStringLiteral("unity") }) {
        if (!path.isEmpty() && pathFor(prefix) == path)
            out.append(prefix);
    }
    return out;
}

void GMenuBackend::start()
{
    QDBusConnection bus = QDBusConnection::sessionBus();
    for (Source *source : { &m_menubar, &m_appMenu }) {
        if (!source->path.isEmpty())
            bus.connect(m_service, source->path, kMenus, QStringLiteral("Changed"),
                        this, SLOT(onMenusChanged(QDBusMessage)));
    }
    QSet<QString> watched;
    for (const QString &prefix : { QStringLiteral("app"), QStringLiteral("win"), QStringLiteral("unity") }) {
        const QString path = pathFor(prefix);
        if (path.isEmpty())
            continue;
        if (!watched.contains(path)) {
            watched.insert(path);
            bus.connect(m_service, path, kActions, QStringLiteral("Changed"),
                        this, SLOT(onActionsChanged(QDBusMessage)));
        }
        describe(prefix, path);
    }
    for (Source *source : { &m_menubar, &m_appMenu }) {
        if (!source->path.isEmpty())
            subscribe(*source, { 0 });
    }
}

QSet<uint> GMenuBackend::readStart(const QDBusArgument &arg, Menus &menus)
{
    QSet<uint> groups;
    arg.beginArray();
    while (!arg.atEnd()) {
        uint group = 0, menu = 0;
        QList<QVariantMap> items;
        arg.beginStructure();
        arg >> group >> menu;
        readItems(arg, items, groups);
        arg.endStructure();
        menus.insert(menuKey(group, menu), items);
    }
    arg.endArray();
    return groups;
}

QSet<uint> GMenuBackend::readChanged(const QDBusArgument &arg, Menus &menus, const QSet<uint> &subscribed)
{
    QSet<uint> groups;
    arg.beginArray();
    while (!arg.atEnd()) {
        uint group = 0, menu = 0, position = 0, removed = 0;
        QList<QVariantMap> added;
        arg.beginStructure();
        arg >> group >> menu >> position >> removed;
        readItems(arg, added, groups);
        arg.endStructure();
        if (!subscribed.contains(group))
            continue;
        QList<QVariantMap> &items = menus[menuKey(group, menu)];
        const qsizetype at = qMin<qsizetype>(position, items.size());
        items.remove(at, qMin<qsizetype>(removed, items.size() - at));
        for (qsizetype i = 0; i < added.size(); ++i)
            items.insert(at + i, added.at(i));
    }
    arg.endArray();
    return groups;
}

void GMenuBackend::readDescriptions(const QDBusArgument &arg, Actions &actions)
{
    arg.beginMap();
    while (!arg.atEnd()) {
        QString name;
        arg.beginMapEntry();
        arg >> name;
        actions.insert(name, readAction(arg));
        arg.endMapEntry();
    }
    arg.endMap();
}

void GMenuBackend::subscribe(Source &source, const QSet<uint> &wanted)
{
    QList<uint> groups;
    for (uint group : wanted) {
        if (!source.groups.contains(group))
            groups.append(group);
    }
    if (groups.isEmpty())
        return;
    for (uint group : std::as_const(groups))
        source.groups.insert(group);
    QDBusMessage message = QDBusMessage::createMethodCall(m_service, source.path, kMenus, QStringLiteral("Start"));
    message << QVariant::fromValue(groups);
    auto *watcher = new QDBusPendingCallWatcher(QDBusConnection::sessionBus().asyncCall(message), this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [this, &source](QDBusPendingCallWatcher *w) {
        w->deleteLater();
        const QDBusMessage reply = w->reply();
        if (reply.type() != QDBusMessage::ReplyMessage || reply.arguments().isEmpty()) {
            qCInfo(lcGMenu) << "Start failed for" << m_service << source.path << reply.errorMessage();
            return;
        }
        const QSet<uint> linked = readStart(reply.arguments().at(0).value<QDBusArgument>(), source.menus);
        subscribe(source, linked);
        schedulePublish();
    });
}

void GMenuBackend::describe(const QString &prefix, const QString &path)
{
    const QDBusMessage message = QDBusMessage::createMethodCall(m_service, path, kActions, QStringLiteral("DescribeAll"));
    auto *watcher = new QDBusPendingCallWatcher(QDBusConnection::sessionBus().asyncCall(message), this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [this, prefix](QDBusPendingCallWatcher *w) {
        w->deleteLater();
        const QDBusMessage reply = w->reply();
        if (reply.type() != QDBusMessage::ReplyMessage || reply.arguments().isEmpty()) {
            qCInfo(lcGMenu) << "DescribeAll failed for" << m_service << prefix << reply.errorMessage();
            return;
        }
        Actions actions;
        readDescriptions(reply.arguments().at(0).value<QDBusArgument>(), actions);
        m_actions.insert(prefix, actions);
        schedulePublish();
    });
}

void GMenuBackend::onMenusChanged(const QDBusMessage &message)
{
    if (message.arguments().isEmpty())
        return;
    Source &source = message.path() == m_menubar.path ? m_menubar : m_appMenu;
    const QSet<uint> linked = readChanged(message.arguments().at(0).value<QDBusArgument>(), source.menus, source.groups);
    subscribe(source, linked);
    schedulePublish();
}

void GMenuBackend::onActionsChanged(const QDBusMessage &message)
{
    const QList<QVariant> args = message.arguments();
    if (args.size() < 4)
        return;
    // One path can carry several prefixes (a GtkMenuBar's "unity." group may sit at the window path).
    for (const QString &prefix : prefixesFor(message.path()))
        applyActionsChanged(m_actions[prefix], args);
    schedulePublish();
}

void GMenuBackend::applyActionsChanged(Actions &actions, const QList<QVariant> &args)
{
    for (const QString &name : qdbus_cast<QStringList>(args.at(0)))
        actions.remove(name);
    const QMap<QString, bool> enabled = qdbus_cast<QMap<QString, bool>>(args.at(1));
    for (auto it = enabled.constBegin(); it != enabled.constEnd(); ++it) {
        if (actions.contains(it.key()))
            actions[it.key()].enabled = it.value();
    }
    const QVariantMap states = qdbus_cast<QVariantMap>(args.at(2));
    for (auto it = states.constBegin(); it != states.constEnd(); ++it) {
        if (actions.contains(it.key())) {
            actions[it.key()].state = it.value();
            actions[it.key()].hasState = true;
        }
    }
    readDescriptions(args.at(3).value<QDBusArgument>(), actions);
}

void GMenuBackend::publishNow()
{
    m_publishTimer.stop();
    if (!publish)
        return;
    QList<AppMenuNode> roots = Builder{ m_menubar.menus, m_actions, QString() }.items(menuKey(0, 0), 0);
    // GTK folds the legacy app menu into its in-window menubar the same way.
    QList<AppMenuNode> appItems = Builder{ m_appMenu.menus, m_actions, QStringLiteral("a:") }.items(menuKey(0, 0), 0);
    if (!appItems.isEmpty()) {
        AppMenuNode app;
        app.key = QStringLiteral("a:");
        app.label = m_paths.appMenuLabel;
        app.submenu = true;
        app.children = appItems;
        roots.prepend(app);
    }
    publish(roots);
}

void GMenuBackend::activate(const QVariant &ref)
{
    const QVariantMap map = ref.toMap();
    const QString full = map.value(QStringLiteral("action")).toString();
    const qsizetype dot = full.indexOf(QLatin1Char('.'));
    const QString path = dot > 0 ? pathFor(full.left(dot)) : QString();
    if (path.isEmpty())
        return;
    QVariantList parameter;
    if (map.contains(QStringLiteral("target")))
        parameter << map.value(QStringLiteral("target"));
    QDBusMessage message = QDBusMessage::createMethodCall(m_service, path, kActions, QStringLiteral("Activate"));
    message << full.mid(dot + 1) << QVariant::fromValue(parameter) << QVariantMap();
    QDBusConnection::sessionBus().call(message, QDBus::NoBlock);
}

void GMenuBackend::aboutToShow(const QVariant &ref)
{
    const QString full = ref.toMap().value(QStringLiteral("submenuAction")).toString();
    const qsizetype dot = full.indexOf(QLatin1Char('.'));
    const QString path = dot > 0 ? pathFor(full.left(dot)) : QString();
    if (path.isEmpty())
        return;
    QDBusMessage message = QDBusMessage::createMethodCall(m_service, path, kActions, QStringLiteral("SetState"));
    message << full.mid(dot + 1) << QVariant::fromValue(QDBusVariant(true)) << QVariantMap();
    QDBusConnection::sessionBus().call(message, QDBus::NoBlock);
}
