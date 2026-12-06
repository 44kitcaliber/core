#include "AppMenuModel.h"
#include "AppMenuRegistrar.h"
#include "DBusMenuBackend.h"

#include <QDBusConnection>
#include <QDBusConnectionInterface>
#include <QDBusMetaType>
#include <QDBusPendingCall>
#include <QDBusSignature>
#include <QDBusVariant>
#include <QDBusVirtualObject>
#include <QtTest>

#include <functional>
#include <memory>

struct FakeLayout {
    int id = 0;
    QVariantMap props;
    QList<FakeLayout> children;
};
Q_DECLARE_METATYPE(FakeLayout)

QDBusArgument &operator<<(QDBusArgument &arg, const FakeLayout &item)
{
    arg.beginStructure();
    arg << item.id << item.props;
    arg.beginArray(QMetaType::fromType<QDBusVariant>());
    for (const FakeLayout &child : item.children)
        arg << QDBusVariant(QVariant::fromValue(child));
    arg.endArray();
    arg.endStructure();
    return arg;
}
const QDBusArgument &operator>>(const QDBusArgument &arg, FakeLayout &) { return arg; }

struct FakeProps {
    int id = 0;
    QVariantMap props;
};
Q_DECLARE_METATYPE(FakeProps)
QDBusArgument &operator<<(QDBusArgument &arg, const FakeProps &p)
{
    arg.beginStructure();
    arg << p.id << p.props;
    arg.endStructure();
    return arg;
}
const QDBusArgument &operator>>(const QDBusArgument &arg, FakeProps &) { return arg; }

struct FakeRemoved {
    int id = 0;
    QStringList names;
};
Q_DECLARE_METATYPE(FakeRemoved)
QDBusArgument &operator<<(QDBusArgument &arg, const FakeRemoved &r)
{
    arg.beginStructure();
    arg << r.id << r.names;
    arg.endStructure();
    return arg;
}
const QDBusArgument &operator>>(const QDBusArgument &arg, FakeRemoved &) { return arg; }

struct FakeLink {
    uint group = 0;
    uint menu = 0;
};
Q_DECLARE_METATYPE(FakeLink)
QDBusArgument &operator<<(QDBusArgument &arg, const FakeLink &l)
{
    arg.beginStructure();
    arg << l.group << l.menu;
    arg.endStructure();
    return arg;
}
const QDBusArgument &operator>>(const QDBusArgument &arg, FakeLink &) { return arg; }

struct FakeMenu {
    uint group = 0;
    uint menu = 0;
    QList<QVariantMap> items;
};
Q_DECLARE_METATYPE(FakeMenu)
QDBusArgument &operator<<(QDBusArgument &arg, const FakeMenu &m)
{
    arg.beginStructure();
    arg << m.group << m.menu << m.items;
    arg.endStructure();
    return arg;
}
const QDBusArgument &operator>>(const QDBusArgument &arg, FakeMenu &) { return arg; }

struct FakeChange {
    uint group = 0;
    uint menu = 0;
    uint position = 0;
    uint removed = 0;
    QList<QVariantMap> added;
};
Q_DECLARE_METATYPE(FakeChange)
QDBusArgument &operator<<(QDBusArgument &arg, const FakeChange &c)
{
    arg.beginStructure();
    arg << c.group << c.menu << c.position << c.removed << c.added;
    arg.endStructure();
    return arg;
}
const QDBusArgument &operator>>(const QDBusArgument &arg, FakeChange &) { return arg; }

struct FakeAction {
    bool enabled = true;
    QDBusSignature type;
    QVariantList state;
};
Q_DECLARE_METATYPE(FakeAction)
QDBusArgument &operator<<(QDBusArgument &arg, const FakeAction &a)
{
    arg.beginStructure();
    arg << a.enabled << a.type << a.state;
    arg.endStructure();
    return arg;
}
const QDBusArgument &operator>>(const QDBusArgument &arg, FakeAction &) { return arg; }

using FakeActions = QMap<QString, FakeAction>;
Q_DECLARE_METATYPE(FakeActions)

namespace {
FakeLayout node(int id, QVariantMap props, QList<FakeLayout> children = {})
{
    return FakeLayout{ id, props, children };
}

const FakeLayout *findLayout(const FakeLayout &root, int id)
{
    if (root.id == id)
        return &root;
    for (const FakeLayout &child : root.children) {
        if (const FakeLayout *hit = findLayout(child, id))
            return hit;
    }
    return nullptr;
}

QVariant link(uint group, uint menu)
{
    return QVariant::fromValue(FakeLink{ group, menu });
}
}

class FakeDBusMenu : public QDBusVirtualObject
{
public:
    FakeLayout root;
    bool needUpdate = false;
    QList<QPair<int, QString>> events;
    QList<int> shown;
    QList<QList<int>> groupRequests;

    QString introspect(const QString &) const override { return {}; }
    bool handleMessage(const QDBusMessage &m, const QDBusConnection &c) override
    {
        const QList<QVariant> args = m.arguments();
        if (m.member() == QLatin1String("GetLayout")) {
            c.send(m.createReply({ uint(1), QVariant::fromValue(root) }));
        } else if (m.member() == QLatin1String("Event")) {
            events.append({ args.at(0).toInt(), args.at(1).toString() });
            c.send(m.createReply());
        } else if (m.member() == QLatin1String("AboutToShow")) {
            shown.append(args.at(0).toInt());
            c.send(m.createReply(QVariant(needUpdate)));
        } else if (m.member() == QLatin1String("GetGroupProperties")) {
            const QList<int> ids = qdbus_cast<QList<int>>(args.at(0));
            groupRequests.append(ids);
            QList<FakeProps> out;
            for (int id : ids) {
                if (const FakeLayout *hit = findLayout(root, id))
                    out.append(FakeProps{ id, hit->props });
            }
            c.send(m.createReply({ QVariant::fromValue(out) }));
        } else {
            return false;
        }
        return true;
    }
};

class FakeGtkExporter : public QDBusVirtualObject
{
public:
    QHash<uint, QList<FakeMenu>> groups;
    QHash<QString, FakeActions> actions;
    QList<QList<uint>> started;
    QList<QList<uint>> ended;
    QList<QStringList> activations;
    QList<QStringList> states;

    QString introspect(const QString &) const override { return {}; }
    bool handleMessage(const QDBusMessage &m, const QDBusConnection &c) override
    {
        const QList<QVariant> args = m.arguments();
        if (m.interface() == QLatin1String("org.gtk.Menus") && m.member() == QLatin1String("Start")) {
            const QList<uint> wanted = qdbus_cast<QList<uint>>(args.at(0));
            started.append(wanted);
            QList<FakeMenu> out;
            for (uint group : wanted)
                out.append(groups.value(group));
            c.send(m.createReply({ QVariant::fromValue(out) }));
        } else if (m.interface() == QLatin1String("org.gtk.Menus") && m.member() == QLatin1String("End")) {
            ended.append(qdbus_cast<QList<uint>>(args.at(0)));
            c.send(m.createReply());
        } else if (m.interface() == QLatin1String("org.gtk.Actions") && m.member() == QLatin1String("DescribeAll")) {
            c.send(m.createReply({ QVariant::fromValue(actions.value(m.path())) }));
        } else if (m.interface() == QLatin1String("org.gtk.Actions") && m.member() == QLatin1String("Activate")) {
            QStringList call{ m.path(), args.at(0).toString() };
            for (const QVariant &p : qdbus_cast<QVariantList>(args.at(1)))
                call << p.toString();
            activations.append(call);
            c.send(m.createReply());
        } else if (m.interface() == QLatin1String("org.gtk.Actions") && m.member() == QLatin1String("SetState")) {
            states.append({ m.path(), args.at(0).toString(), qvariant_cast<QDBusVariant>(args.at(1)).variant().toString() });
            c.send(m.createReply());
        } else {
            return false;
        }
        return true;
    }
};

class AppMenuTest : public QObject
{
    Q_OBJECT

private:
    static bool haveBus() { return QDBusConnection::sessionBus().isConnected(); }

    static bool callFrom(const QDBusConnection &connection, const QDBusMessage &message, QDBusMessage *reply = nullptr)
    {
        // The registry lives on this thread, so a blocking call would deadlock.
        QDBusPendingCall call = connection.asyncCall(message);
        QElapsedTimer timer;
        timer.start();
        while (!call.isFinished() && timer.elapsed() < 5000)
            QCoreApplication::processEvents(QEventLoop::AllEvents, 20);
        if (reply)
            *reply = call.reply();
        return call.isFinished() && !call.isError();
    }

    static QDBusMessage registrarCall(const QString &iface, const QString &method)
    {
        return QDBusMessage::createMethodCall(QStringLiteral("com.canonical.AppMenu.Registrar"),
                                              QStringLiteral("/com/canonical/AppMenu/Registrar"), iface, method);
    }

    // A named connection stays open while any QDBusConnection copy refers to it.
    static void release(QDBusConnection &connection, const QString &name)
    {
        connection = QDBusConnection(QStringLiteral("released"));
        QDBusConnection::disconnectFromBus(name);
    }

    static AppMenuItem *at(const QList<AppMenuItem *> &items, int i) { return items.value(i); }

private slots:
    void initTestCase()
    {
        qDBusRegisterMetaType<FakeLayout>();
        qDBusRegisterMetaType<FakeProps>();
        qDBusRegisterMetaType<QList<FakeProps>>();
        qDBusRegisterMetaType<FakeRemoved>();
        qDBusRegisterMetaType<QList<FakeRemoved>>();
        qDBusRegisterMetaType<QList<QStringList>>();
        qDBusRegisterMetaType<FakeLink>();
        qDBusRegisterMetaType<QList<QVariantMap>>();
        qDBusRegisterMetaType<FakeMenu>();
        qDBusRegisterMetaType<QList<FakeMenu>>();
        qDBusRegisterMetaType<FakeChange>();
        qDBusRegisterMetaType<QList<FakeChange>>();
        qDBusRegisterMetaType<FakeAction>();
        qDBusRegisterMetaType<FakeActions>();
        qDBusRegisterMetaType<QMap<QString, bool>>();
    }

    void textHelpers()
    {
        int index = -2;
        QCOMPARE(AppMenuText::stripMnemonic(QStringLiteral("_File"), &index), QStringLiteral("File"));
        QCOMPARE(index, 0);
        QCOMPARE(AppMenuText::stripMnemonic(QStringLiteral("Save _As__copy"), &index), QStringLiteral("Save As_copy"));
        QCOMPARE(index, 5);
        QCOMPARE(AppMenuText::stripMnemonic(QStringLiteral("snake__case"), &index), QStringLiteral("snake_case"));
        QCOMPARE(index, -1);
        QCOMPARE(AppMenuText::gtkAccel(QStringLiteral("<Primary><Shift>s")), QString::fromUtf16(u"\u2303\u21E7S"));
        QCOMPARE(AppMenuText::gtkAccel(QStringLiteral("<Control>plus")), QString::fromUtf16(u"\u2303+"));
        QCOMPARE(AppMenuText::gtkAccel(QStringLiteral("F11")), QStringLiteral("F11"));
        QCOMPARE(AppMenuText::gtkAccel(QString()), QString());
        QCOMPARE(AppMenuText::dbusmenuShortcut({ QStringLiteral("Control"), QStringLiteral("Alt"), QStringLiteral("Delete") }),
                 QString::fromUtf16(u"Alt+\u2303Delete"));
        QCOMPARE(AppMenuText::dbusmenuShortcut({ QStringLiteral("Super"), QStringLiteral("page_up") }), QString::fromUtf16(u"\u2318Page up"));
    }

    // Untrusted layouts: a self/ancestor reference, a deep chain and a fan-out DAG must not
    // recurse without bound (an Electron app once crashed the shell this way).
    void dbusmenuMalformedLayouts()
    {
        using Entry = DBusMenuBackend::Entry;
        auto item = [](const QString &label, QList<int> children) {
            Entry e;
            e.props.insert(QStringLiteral("label"), label);
            e.children = children;
            return e;
        };

        QHash<int, Entry> cyclic;
        cyclic.insert(0, item(QString(), { 1 }));
        cyclic.insert(1, item(QStringLiteral("File"), { 1, 2, 0 }));
        cyclic.insert(2, item(QStringLiteral("Open"), { 1 }));
        const AppMenuNode root = DBusMenuBackend::toNode(0, cyclic);
        QCOMPARE(root.children.size(), 1);
        const AppMenuNode file = root.children.first();
        QCOMPARE(file.label, QStringLiteral("File"));
        QCOMPARE(file.children.size(), 1);
        QCOMPARE(file.children.first().label, QStringLiteral("Open"));
        QVERIFY(file.children.first().children.isEmpty());

        QHash<int, Entry> chain;
        for (int i = 0; i < 1000; ++i)
            chain.insert(i, item(QString::number(i), { i + 1 }));
        AppMenuNode node = DBusMenuBackend::toNode(0, chain);
        int depth = 0;
        while (!node.children.isEmpty()) {
            node = node.children.first();
            ++depth;
        }
        QCOMPARE(depth, DBusMenuBackend::kMaxDepth);

        QHash<int, Entry> fan;
        for (int i = 0; i < 40; ++i)
            fan.insert(i, item(QString::number(i), QList<int>(8, i + 1)));
        std::function<int(const AppMenuNode &)> count = [&](const AppMenuNode &n) {
            int total = 1;
            for (const AppMenuNode &c : n.children)
                total += count(c);
            return total;
        };
        QVERIFY(count(DBusMenuBackend::toNode(0, fan)) <= DBusMenuBackend::kMaxNodes);
    }

    // Must run first: it is the only test that sees the registry before it exists.
    void registrarWaitsForFreeName()
    {
        if (!haveBus())
            QSKIP("no session bus");
        QDBusConnection squatter = QDBusConnection::connectToBus(QDBusConnection::SessionBus, QStringLiteral("squatter"));
        const auto taken = squatter.interface()->registerService(QStringLiteral("com.canonical.AppMenu.Registrar"));
        if (!taken.isValid() || taken.value() != QDBusConnectionInterface::ServiceRegistered)
            QSKIP("com.canonical.AppMenu.Registrar is owned by another process on this bus");
        squatter.interface()->unregisterService(QStringLiteral("com.canonical.AppMenu.Registrar"));
        // Not claimed until enabled: apps would otherwise drop their in-window menus.
        QTest::qWait(100);
        QVERIFY(!AppMenuRegistry::instance()->ownsName());
        QVERIFY(!squatter.interface()->isServiceRegistered(QStringLiteral("com.canonical.AppMenu.Registrar")).value());
        QVERIFY(squatter.interface()->registerService(QStringLiteral("com.canonical.AppMenu.Registrar")).value()
                == QDBusConnectionInterface::ServiceRegistered);
        AppMenuRegistry::instance()->enable();
        QVERIFY(!AppMenuRegistry::instance()->ownsName());
        squatter.interface()->unregisterService(QStringLiteral("com.canonical.AppMenu.Registrar"));
        QTRY_VERIFY(AppMenuRegistry::instance()->ownsName());
        release(squatter, QStringLiteral("squatter"));
    }

    void registrarTracksClients()
    {
        if (!haveBus() || !AppMenuRegistry::instance()->ownsName())
            QSKIP("registrar name unavailable on this bus");
        AppMenuRegistry *registry = AppMenuRegistry::instance();
        QDBusConnection client = QDBusConnection::connectToBus(QDBusConnection::SessionBus, QStringLiteral("registrar-client"));
        const QString name = client.baseService();

        QDBusMessage reg = registrarCall(QStringLiteral("com.canonical.AppMenu.Registrar"), QStringLiteral("RegisterWindow"));
        reg << uint(42) << QVariant::fromValue(QDBusObjectPath(QStringLiteral("/MenuBar/7")));
        QVERIFY(callFrom(client, reg));
        QDBusMessage pid = registrarCall(QStringLiteral("org.lerp.AppMenuRegistrar1"), QStringLiteral("RegisterForPid"));
        pid << uint(4242) << QVariant::fromValue(QDBusObjectPath(QStringLiteral("/wine/menu")));
        QVERIFY(callFrom(client, pid));

        QVariantMap hit = registry->resolve({ { QStringLiteral("xwaylandWindowId"), 42 }, { QStringLiteral("pid"), 4242 } });
        QCOMPARE(hit.value(QStringLiteral("type")).toString(), QStringLiteral("dbusmenu"));
        QCOMPARE(hit.value(QStringLiteral("service")).toString(), name);
        QCOMPARE(hit.value(QStringLiteral("path")).toString(), QStringLiteral("/MenuBar/7"));
        hit = registry->resolve({ { QStringLiteral("xwaylandWindowId"), 0 }, { QStringLiteral("pid"), 4242.0 } });
        QCOMPARE(hit.value(QStringLiteral("path")).toString(), QStringLiteral("/wine/menu"));
        QVERIFY(registry->resolve({ { QStringLiteral("pid"), 1 } }).isEmpty());

        const QVariantMap kde{ { QStringLiteral("type"), QStringLiteral("dbusmenu") },
                               { QStringLiteral("service"), QStringLiteral(":1.99") },
                               { QStringLiteral("path"), QStringLiteral("/MenuBar/1") } };
        hit = registry->resolve({ { QStringLiteral("appMenu"), kde }, { QStringLiteral("xwaylandWindowId"), 42 } });
        QCOMPARE(hit.value(QStringLiteral("service")).toString(), QStringLiteral(":1.99"));
        const QVariantMap gtk{ { QStringLiteral("type"), QStringLiteral("gmenu") },
                               { QStringLiteral("service"), QStringLiteral(":1.98") },
                               { QStringLiteral("menubarPath"), QStringLiteral("/org/x/menus/menubar") },
                               { QStringLiteral("appMenuPath"), QString() },
                               { QStringLiteral("applicationPath"), QStringLiteral("/org/x") },
                               { QStringLiteral("windowPath"), QStringLiteral("/org/x/window/1") },
                               { QStringLiteral("appId"), QStringLiteral("org.x") } };
        hit = registry->resolve({ { QStringLiteral("appMenu"), gtk } });
        QCOMPARE(hit.value(QStringLiteral("type")).toString(), QStringLiteral("gmenu"));
        QCOMPARE(hit.value(QStringLiteral("windowPath")).toString(), QStringLiteral("/org/x/window/1"));
        // A gmenu without a menubar falls through to the registrar.
        QVariantMap noBar = gtk;
        noBar.insert(QStringLiteral("menubarPath"), QString());
        hit = registry->resolve({ { QStringLiteral("appMenu"), noBar }, { QStringLiteral("xwaylandWindowId"), 42 } });
        QCOMPARE(hit.value(QStringLiteral("path")).toString(), QStringLiteral("/MenuBar/7"));
        // GTK4 sends set_dbus_properties with only the application/window paths when it has
        // no menubar and no app menu: that is "no menu", so the pid entry still wins.
        noBar.insert(QStringLiteral("appMenuPath"), QString());
        hit = registry->resolve({ { QStringLiteral("appMenu"), noBar }, { QStringLiteral("xwaylandWindowId"), 0 }, { QStringLiteral("pid"), 4242 } });
        QCOMPARE(hit.value(QStringLiteral("path")).toString(), QStringLiteral("/wine/menu"));
        // A legacy GNOME app menu alone is still a menu.
        noBar.insert(QStringLiteral("appMenuPath"), QStringLiteral("/org/x/menus/appmenu"));
        hit = registry->resolve({ { QStringLiteral("appMenu"), noBar }, { QStringLiteral("pid"), 4242 } });
        QCOMPARE(hit.value(QStringLiteral("type")).toString(), QStringLiteral("gmenu"));
        QCOMPARE(hit.value(QStringLiteral("appMenuPath")).toString(), QStringLiteral("/org/x/menus/appmenu"));
        QCOMPARE(hit.value(QStringLiteral("appId")).toString(), QStringLiteral("org.x"));

        QDBusMessage reply;
        QDBusMessage get = registrarCall(QStringLiteral("com.canonical.AppMenu.Registrar"), QStringLiteral("GetMenuForWindow"));
        get << uint(42);
        QVERIFY(callFrom(client, get, &reply));
        QCOMPARE(reply.arguments().value(0).toString(), name);
        QCOMPARE(reply.arguments().value(1).value<QDBusObjectPath>().path(), QStringLiteral("/MenuBar/7"));
        QVERIFY(callFrom(client, registrarCall(QStringLiteral("com.canonical.AppMenu.Registrar"), QStringLiteral("GetMenus")), &reply));
        const QList<AppMenuRegistrarEntry> menus = qdbus_cast<QList<AppMenuRegistrarEntry>>(reply.arguments().value(0));
        QCOMPARE(menus.size(), 1);
        QCOMPARE(menus.first().window, 42u);

        // Only the registering client may unregister its window.
        QDBusConnection other = QDBusConnection::connectToBus(QDBusConnection::SessionBus, QStringLiteral("registrar-other"));
        QDBusMessage unreg = registrarCall(QStringLiteral("com.canonical.AppMenu.Registrar"), QStringLiteral("UnregisterWindow"));
        unreg << uint(42);
        QVERIFY(callFrom(other, unreg));
        QVERIFY(!registry->resolve({ { QStringLiteral("xwaylandWindowId"), 42 } }).isEmpty());
        release(other, QStringLiteral("registrar-other"));

        const int before = registry->revision();
        release(client, QStringLiteral("registrar-client"));
        QTRY_VERIFY(registry->resolve({ { QStringLiteral("xwaylandWindowId"), 42 } }).isEmpty());
        QVERIFY(registry->resolve({ { QStringLiteral("pid"), 4242 } }).isEmpty());
        QVERIFY(registry->revision() > before);
    }

    void dbusmenuModel()
    {
        if (!haveBus())
            QSKIP("no session bus");
        QDBusConnection client = QDBusConnection::connectToBus(QDBusConnection::SessionBus, QStringLiteral("dbusmenu-app"));
        FakeDBusMenu fake;
        const QVariant ctrlO = QVariant::fromValue(QList<QStringList>{ { QStringLiteral("Control"), QStringLiteral("o") } });
        fake.root = node(0, {}, {
            node(1, { { QStringLiteral("label"), QStringLiteral("_File") }, { QStringLiteral("children-display"), QStringLiteral("submenu") } }, {
                node(10, { { QStringLiteral("label"), QStringLiteral("_Open…") }, { QStringLiteral("shortcut"), ctrlO } }),
                node(11, { { QStringLiteral("type"), QStringLiteral("separator") } }),
                node(12, { { QStringLiteral("label"), QStringLiteral("Auto _Save") }, { QStringLiteral("toggle-type"), QStringLiteral("checkmark") },
                           { QStringLiteral("toggle-state"), 1 } }),
                node(13, { { QStringLiteral("label"), QStringLiteral("Disabled") }, { QStringLiteral("enabled"), false } }),
                node(14, { { QStringLiteral("label"), QStringLiteral("Hidden") }, { QStringLiteral("visible"), false } }),
            }),
            node(2, { { QStringLiteral("label"), QStringLiteral("_Edit") }, { QStringLiteral("children-display"), QStringLiteral("submenu") } }),
        });
        QVERIFY(client.registerVirtualObject(QStringLiteral("/MenuBar/1"), &fake));

        auto model = std::make_unique<AppMenuModel>();
        model->setType(QStringLiteral("dbusmenu"));
        model->setService(client.baseService());
        model->setPath(QStringLiteral("/MenuBar/1"));
        QTRY_COMPARE(model->count(), 2);

        AppMenuItem *file = at(model->items(), 0);
        QCOMPARE(file->label(), QStringLiteral("File"));
        QCOMPARE(file->mnemonicIndex(), 0);
        QVERIFY(file->hasChildren());
        QCOMPARE(file->count(), 5);
        AppMenuItem *open = at(file->childItems(), 0);
        QCOMPARE(open->label(), QStringLiteral("Open…"));
        QCOMPARE(open->shortcut(), QString::fromUtf16(u"\u2303O"));
        QVERIFY(at(file->childItems(), 1)->isSeparator());
        AppMenuItem *autosave = at(file->childItems(), 2);
        QCOMPARE(autosave->toggleType(), QStringLiteral("checkmark"));
        QCOMPARE(autosave->toggleState(), 1);
        AppMenuItem *disabled = at(file->childItems(), 3);
        QVERIFY(!disabled->isEnabled());
        QVERIFY(!at(file->childItems(), 4)->isVisible());
        AppMenuItem *edit = at(model->items(), 1);
        QVERIFY(edit->hasChildren());
        QCOMPARE(edit->count(), 0);

        open->activate();
        QTRY_COMPARE(fake.events.size(), 1);
        QCOMPARE(fake.events.first(), qMakePair(10, QStringLiteral("clicked")));
        disabled->activate();
        QTest::qWait(50);
        QCOMPARE(fake.events.size(), 1);

        QSignalSpy revisions(model.get(), &AppMenuModel::revisionChanged);
        QDBusMessage props = QDBusMessage::createSignal(QStringLiteral("/MenuBar/1"), QStringLiteral("com.canonical.dbusmenu"),
                                                        QStringLiteral("ItemsPropertiesUpdated"));
        props << QVariant::fromValue(QList<FakeProps>{ { 13, { { QStringLiteral("enabled"), true } } } })
              << QVariant::fromValue(QList<FakeRemoved>{ { 12, { QStringLiteral("toggle-state") } } });
        QVERIFY(client.send(props));
        QTRY_VERIFY(disabled->isEnabled());
        QCOMPARE(autosave->toggleState(), 0);
        QCOMPARE(at(file->childItems(), 3), disabled);
        QVERIFY(revisions.size() >= 1);

        // AboutToShow without relayout refreshes the submenu's entries via GetGroupProperties.
        file->aboutToShow();
        QTRY_COMPARE(fake.groupRequests.size(), 1);
        QCOMPARE(fake.groupRequests.first(), (QList<int>{ 10, 11, 12, 13, 14 }));
        QTRY_VERIFY(!disabled->isEnabled());

        // Lazily populated submenu: AboutToShow says a relayout is due.
        fake.needUpdate = true;
        fake.root.children[1].children = { node(20, { { QStringLiteral("label"), QStringLiteral("_Undo") } }) };
        edit->aboutToShow();
        QTRY_COMPARE(edit->count(), 1);
        QCOMPARE(fake.shown.last(), 2);
        QCOMPARE(at(model->items(), 0), file);
        QCOMPARE(at(edit->childItems(), 0)->label(), QStringLiteral("Undo"));

        fake.root.children.removeLast();
        QDBusMessage relayout = QDBusMessage::createSignal(QStringLiteral("/MenuBar/1"), QStringLiteral("com.canonical.dbusmenu"),
                                                           QStringLiteral("LayoutUpdated"));
        relayout << uint(2) << 0;
        QVERIFY(client.send(relayout));
        QTRY_COMPARE(model->count(), 1);

        client.unregisterObject(QStringLiteral("/MenuBar/1"));
        release(client, QStringLiteral("dbusmenu-app"));
        QTRY_COMPARE(model->count(), 0);
    }

    // A GMenu whose sections and submenus point back at themselves must build a bounded tree.
    void gmenuCyclicMenus()
    {
        if (!haveBus())
            QSKIP("no session bus");
        QDBusConnection client = QDBusConnection::connectToBus(QDBusConnection::SessionBus, QStringLiteral("gtk-cyclic"));
        FakeGtkExporter fake;
        auto item = [](std::initializer_list<std::pair<const QString, QVariant>> values) { return QVariantMap(values); };
        QList<QVariantMap> loop;
        for (int i = 0; i < 6; ++i)
            loop.append(item({ { QStringLiteral(":section"), link(0, 1) } }));
        loop.append(item({ { QStringLiteral("label"), QStringLiteral("Back") }, { QStringLiteral(":submenu"), link(0, 0) } }));
        fake.groups.insert(0, {
            { 0, 0, { item({ { QStringLiteral("label"), QStringLiteral("_File") }, { QStringLiteral(":submenu"), link(0, 1) } }) } },
            { 0, 1, loop },
        });
        QVERIFY(client.registerVirtualObject(QStringLiteral("/org/cyclic"), &fake, QDBusConnection::SubPath));

        auto model = std::make_unique<AppMenuModel>();
        model->setType(QStringLiteral("gmenu"));
        model->setService(client.baseService());
        model->setMenubarPath(QStringLiteral("/org/cyclic/menus/menubar"));
        QTRY_COMPARE(model->count(), 1);
        QCOMPARE(at(model->items(), 0)->label(), QStringLiteral("File"));
        model.reset();
        client.unregisterObject(QStringLiteral("/org/cyclic"), QDBusConnection::UnregisterTree);
        QDBusConnection::disconnectFromBus(QStringLiteral("gtk-cyclic"));
    }

    void gmenuModel()
    {
        if (!haveBus())
            QSKIP("no session bus");
        QDBusConnection client = QDBusConnection::connectToBus(QDBusConnection::SessionBus, QStringLiteral("gtk-app"));
        FakeGtkExporter fake;
        auto item = [](std::initializer_list<std::pair<const QString, QVariant>> values) { return QVariantMap(values); };
        fake.groups.insert(0, {
            { 0, 0, { item({ { QStringLiteral("label"), QStringLiteral("_File") }, { QStringLiteral(":submenu"), link(0, 1) } }),
                      item({ { QStringLiteral("label"), QStringLiteral("_View") }, { QStringLiteral(":submenu"), link(1, 0) } }) } },
            { 0, 1, { item({ { QStringLiteral(":section"), link(0, 2) } }),
                      item({ { QStringLiteral(":section"), link(0, 3) }, { QStringLiteral("label"), QStringLiteral("Recent") } }) } },
            { 0, 2, { item({ { QStringLiteral("label"), QStringLiteral("_New") }, { QStringLiteral("action"), QStringLiteral("app.new") },
                             { QStringLiteral("accel"), QStringLiteral("<Primary>n") } }),
                      item({ { QStringLiteral("label"), QStringLiteral("Missing") }, { QStringLiteral("action"), QStringLiteral("app.missing") } }) } },
            { 0, 3, { item({ { QStringLiteral("label"), QStringLiteral("_Quit") }, { QStringLiteral("action"), QStringLiteral("app.quit") },
                             { QStringLiteral("accel"), QStringLiteral("<Primary>q") } }) } },
        });
        fake.groups.insert(1, {
            { 1, 0, { item({ { QStringLiteral("label"), QStringLiteral("Dark") }, { QStringLiteral("action"), QStringLiteral("win.dark") } }),
                      item({ { QStringLiteral("label"), QStringLiteral("Small") }, { QStringLiteral("action"), QStringLiteral("win.size") },
                             { QStringLiteral("target"), QStringLiteral("small") } }),
                      item({ { QStringLiteral("label"), QStringLiteral("Large") }, { QStringLiteral("action"), QStringLiteral("win.size") },
                             { QStringLiteral("target"), QStringLiteral("large") } }) } },
        });
        fake.actions.insert(QStringLiteral("/org/test"), {
            { QStringLiteral("new"), { true, QDBusSignature(QString()), {} } },
            { QStringLiteral("quit"), { true, QDBusSignature(QString()), {} } },
        });
        fake.actions.insert(QStringLiteral("/org/test/window/1"), {
            { QStringLiteral("dark"), { true, QDBusSignature(QString()), { true } } },
            { QStringLiteral("size"), { true, QDBusSignature(QStringLiteral("s")), { QStringLiteral("large") } } },
        });
        QVERIFY(client.registerVirtualObject(QStringLiteral("/org/test"), &fake, QDBusConnection::SubPath));

        auto model = std::make_unique<AppMenuModel>();
        model->setType(QStringLiteral("gmenu"));
        model->setService(client.baseService());
        model->setMenubarPath(QStringLiteral("/org/test/menus/menubar"));
        model->setApplicationPath(QStringLiteral("/org/test"));
        model->setWindowPath(QStringLiteral("/org/test/window/1"));
        QTRY_COMPARE(model->count(), 2);
        AppMenuItem *view = at(model->items(), 1);
        QTRY_COMPARE(view->count(), 3);
        QTRY_COMPARE(at(view->childItems(), 0)->toggleType(), QStringLiteral("checkmark"));
        QCOMPARE(fake.started.value(0), QList<uint>{ 0 });
        QCOMPARE(fake.started.value(1), QList<uint>{ 1 });

        AppMenuItem *file = at(model->items(), 0);
        QCOMPARE(file->label(), QStringLiteral("File"));
        QCOMPARE(file->mnemonicIndex(), 0);
        QCOMPARE(file->count(), 5);
        const QList<AppMenuItem *> rows = file->childItems();
        QCOMPARE(rows.at(0)->label(), QStringLiteral("New"));
        QCOMPARE(rows.at(0)->shortcut(), QString::fromUtf16(u"\u2303N"));
        QVERIFY(rows.at(0)->isEnabled());
        QCOMPARE(rows.at(1)->label(), QStringLiteral("Missing"));
        QVERIFY(!rows.at(1)->isEnabled());
        QVERIFY(rows.at(2)->isSeparator());
        QCOMPARE(rows.at(3)->label(), QStringLiteral("Recent"));
        QVERIFY(!rows.at(3)->isEnabled());
        QCOMPARE(rows.at(4)->shortcut(), QString::fromUtf16(u"\u2303Q"));

        AppMenuItem *dark = at(view->childItems(), 0);
        AppMenuItem *small = at(view->childItems(), 1);
        AppMenuItem *large = at(view->childItems(), 2);
        QCOMPARE(dark->toggleState(), 1);
        QCOMPARE(small->toggleType(), QStringLiteral("radio"));
        QCOMPARE(small->toggleState(), 0);
        QCOMPARE(large->toggleState(), 1);

        rows.at(4)->activate();
        small->activate();
        QTRY_COMPARE(fake.activations.size(), 2);
        QCOMPARE(fake.activations.at(0), (QStringList{ QStringLiteral("/org/test"), QStringLiteral("quit") }));
        QCOMPARE(fake.activations.at(1), (QStringList{ QStringLiteral("/org/test/window/1"), QStringLiteral("size"), QStringLiteral("small") }));

        QDBusMessage state = QDBusMessage::createSignal(QStringLiteral("/org/test/window/1"), QStringLiteral("org.gtk.Actions"),
                                                        QStringLiteral("Changed"));
        state << QStringList() << QVariant::fromValue(QMap<QString, bool>{ { QStringLiteral("dark"), false } })
              << QVariantMap{ { QStringLiteral("size"), QStringLiteral("small") } }
              << QVariant::fromValue(FakeActions());
        QVERIFY(client.send(state));
        QTRY_COMPARE(small->toggleState(), 1);
        QCOMPARE(large->toggleState(), 0);
        QVERIFY(!dark->isEnabled());
        QCOMPARE(at(view->childItems(), 1), small);

        QDBusMessage changed = QDBusMessage::createSignal(QStringLiteral("/org/test/menus/menubar"), QStringLiteral("org.gtk.Menus"),
                                                          QStringLiteral("Changed"));
        changed << QVariant::fromValue(QList<FakeChange>{
            { 0, 2, 0, 1, { item({ { QStringLiteral("label"), QStringLiteral("_Open") }, { QStringLiteral("action"), QStringLiteral("app.new") } }) } } });
        QVERIFY(client.send(changed));
        QTRY_COMPARE(file->childItems().value(0)->label(), QStringLiteral("Open"));
        QCOMPARE(file->count(), 5);

        model.reset();
        QTRY_COMPARE(fake.ended.size(), 1);
        QList<uint> ended = fake.ended.first();
        std::sort(ended.begin(), ended.end());
        QCOMPARE(ended, (QList<uint>{ 0, 1 }));
        client.unregisterObject(QStringLiteral("/org/test"), QDBusConnection::UnregisterTree);
        release(client, QStringLiteral("gtk-app"));
    }

    // appmenu-gtk-module (SWT apps such as DBeaver): "unity." actions live at the menubar path, and
    // submenus fill when their "submenu-action" state is set.
    void gmenuGtkModule()
    {
        if (!haveBus())
            QSKIP("no session bus");
        QDBusConnection client = QDBusConnection::connectToBus(QDBusConnection::SessionBus, QStringLiteral("gtk-module"));
        auto item = [](std::initializer_list<std::pair<const QString, QVariant>> values) { return QVariantMap(values); };
        const QString path = QStringLiteral("/org/appmenu/gtk/window/menus/menubar/0");
        FakeGtkExporter fake;
        fake.groups.insert(0, {
            { 0, 0, { item({ { QStringLiteral("label"), QStringLiteral("_File") }, { QStringLiteral(":submenu"), link(0, 1) },
                             { QStringLiteral("action"), QStringLiteral("unity.file") },
                             { QStringLiteral("submenu-action"), QStringLiteral("unity.sub0") } }) } },
            { 0, 1, { item({ { QStringLiteral("label"), QStringLiteral("_Save") }, { QStringLiteral("action"), QStringLiteral("unity.save") } }),
                      item({ { QStringLiteral("label"), QStringLiteral("Print") }, { QStringLiteral("action"), QStringLiteral("unity.print") } }) } },
        });
        fake.actions.insert(path, {
            { QStringLiteral("file"), { true, QDBusSignature(QString()), {} } },
            { QStringLiteral("save"), { true, QDBusSignature(QString()), {} } },
            { QStringLiteral("print"), { false, QDBusSignature(QString()), {} } },
            { QStringLiteral("sub0"), { true, QDBusSignature(QString()), { false } } },
        });
        QVERIFY(client.registerVirtualObject(path, &fake));

        auto model = std::make_unique<AppMenuModel>();
        model->setType(QStringLiteral("gmenu"));
        model->setService(client.baseService());
        model->setMenubarPath(path);
        QTRY_COMPARE(model->count(), 1);
        AppMenuItem *file = at(model->items(), 0);
        QTRY_COMPARE(file->count(), 2);
        QTRY_VERIFY(file->isEnabled());
        QTRY_VERIFY(at(file->childItems(), 0)->isEnabled());
        QVERIFY(!at(file->childItems(), 1)->isEnabled());

        file->aboutToShow();
        QTRY_COMPARE(fake.states.size(), 1);
        QCOMPARE(fake.states.first(), (QStringList{ path, QStringLiteral("sub0"), QStringLiteral("true") }));
        at(file->childItems(), 0)->activate();
        QTRY_COMPARE(fake.activations.size(), 1);
        QCOMPARE(fake.activations.first(), (QStringList{ path, QStringLiteral("save") }));

        model.reset();
        client.unregisterObject(path);
        release(client, QStringLiteral("gtk-module"));
    }

    void gmenuLegacyAppMenu()
    {
        if (!haveBus())
            QSKIP("no session bus");
        QDBusConnection client = QDBusConnection::connectToBus(QDBusConnection::SessionBus, QStringLiteral("gtk-legacy"));
        auto item = [](std::initializer_list<std::pair<const QString, QVariant>> values) { return QVariantMap(values); };
        FakeGtkExporter appMenu, menubar, actions;
        appMenu.groups.insert(0, {
            { 0, 0, { item({ { QStringLiteral(":section"), link(0, 1) } }) } },
            { 0, 1, { item({ { QStringLiteral("label"), QStringLiteral("_Preferences") }, { QStringLiteral("action"), QStringLiteral("app.prefs") } }),
                      item({ { QStringLiteral("label"), QStringLiteral("_Quit") }, { QStringLiteral("action"), QStringLiteral("app.quit") } }) } },
        });
        menubar.groups.insert(0, {
            { 0, 0, { item({ { QStringLiteral("label"), QStringLiteral("_Help") }, { QStringLiteral(":submenu"), link(0, 1) } }) } },
            { 0, 1, { item({ { QStringLiteral("label"), QStringLiteral("_About") }, { QStringLiteral("action"), QStringLiteral("app.about") } }) } },
        });
        actions.actions.insert(QStringLiteral("/org/legacy"), {
            { QStringLiteral("prefs"), { true, QDBusSignature(QString()), {} } },
            { QStringLiteral("quit"), { true, QDBusSignature(QString()), {} } },
            { QStringLiteral("about"), { true, QDBusSignature(QString()), {} } },
        });
        QVERIFY(client.registerVirtualObject(QStringLiteral("/org/legacy"), &actions));
        QVERIFY(client.registerVirtualObject(QStringLiteral("/org/legacy/menus/appmenu"), &appMenu));
        QVERIFY(client.registerVirtualObject(QStringLiteral("/org/legacy/menus/menubar"), &menubar));

        auto model = std::make_unique<AppMenuModel>();
        model->setType(QStringLiteral("gmenu"));
        model->setService(client.baseService());
        model->setAppMenuPath(QStringLiteral("/org/legacy/menus/appmenu"));
        model->setAppId(QStringLiteral("org.example.Legacy"));
        model->setApplicationPath(QStringLiteral("/org/legacy"));
        QTRY_COMPARE(model->count(), 1);
        AppMenuItem *app = at(model->items(), 0);
        QCOMPARE(app->label(), QStringLiteral("Legacy"));
        QVERIFY(app->hasChildren());
        QTRY_COMPARE(app->count(), 2);
        QCOMPARE(at(app->childItems(), 0)->label(), QStringLiteral("Preferences"));
        QTRY_VERIFY(at(app->childItems(), 1)->isEnabled());
        at(app->childItems(), 1)->activate();
        QTRY_COMPARE(actions.activations.size(), 1);
        QCOMPARE(actions.activations.first(), (QStringList{ QStringLiteral("/org/legacy"), QStringLiteral("quit") }));

        // With a menubar too, the app menu comes first, as GTK shows it in-window.
        model->setMenubarPath(QStringLiteral("/org/legacy/menus/menubar"));
        QTRY_COMPARE(model->count(), 2);
        QCOMPARE(at(model->items(), 0)->label(), QStringLiteral("Legacy"));
        QCOMPARE(at(model->items(), 1)->label(), QStringLiteral("Help"));
        QTRY_COMPARE(at(model->items(), 1)->count(), 1);

        model.reset();
        QTRY_COMPARE(appMenu.ended.size(), 1);
        QTRY_COMPARE(menubar.ended.size(), 1);
        for (const QString &path : { QStringLiteral("/org/legacy"), QStringLiteral("/org/legacy/menus/appmenu"),
                                     QStringLiteral("/org/legacy/menus/menubar") })
            client.unregisterObject(path);
        release(client, QStringLiteral("gtk-legacy"));
    }
};

QTEST_GUILESS_MAIN(AppMenuTest)
#include "tst_appmenu.moc"
