#include "AppMenuModel.h"

#include "DBusMenuBackend.h"
#include "GMenuBackend.h"

#include <QLoggingCategory>

Q_LOGGING_CATEGORY(lcAppMenu, "lerp.appmenu", QtInfoMsg)

namespace AppMenuText {

QString stripMnemonic(const QString &raw, int *mnemonicIndex)
{
    QString out;
    out.reserve(raw.size());
    int index = -1;
    for (qsizetype i = 0; i < raw.size(); ++i) {
        const QChar c = raw.at(i);
        if (c != QLatin1Char('_')) {
            out.append(c);
            continue;
        }
        if (i + 1 >= raw.size())
            break;
        const QChar next = raw.at(++i);
        if (next != QLatin1Char('_') && index < 0)
            index = int(out.size());
        out.append(next);
    }
    if (mnemonicIndex)
        *mnemonicIndex = index;
    return out;
}

static QString keyName(const QString &key)
{
    static const QHash<QString, QString> names = {
        { QStringLiteral("plus"), QStringLiteral("+") },
        { QStringLiteral("minus"), QStringLiteral("-") },
        { QStringLiteral("equal"), QStringLiteral("=") },
        { QStringLiteral("comma"), QStringLiteral(",") },
        { QStringLiteral("period"), QStringLiteral(".") },
        { QStringLiteral("slash"), QStringLiteral("/") },
        { QStringLiteral("backslash"), QStringLiteral("\\") },
        { QStringLiteral("question"), QStringLiteral("?") },
        { QStringLiteral("semicolon"), QStringLiteral(";") },
        { QStringLiteral("apostrophe"), QStringLiteral("'") },
        { QStringLiteral("grave"), QStringLiteral("`") },
        { QStringLiteral("bracketleft"), QStringLiteral("[") },
        { QStringLiteral("bracketright"), QStringLiteral("]") },
        { QStringLiteral("KP_Add"), QStringLiteral("+") },
        { QStringLiteral("KP_Subtract"), QStringLiteral("-") },
        { QStringLiteral("Escape"), QStringLiteral("Esc") },
    };
    const auto it = names.constFind(key);
    if (it != names.constEnd())
        return it.value();
    if (key.size() == 1)
        return key.toUpper();
    QString out = key;
    out.replace(QLatin1Char('_'), QLatin1Char(' '));
    out[0] = out.at(0).toUpper();
    return out;
}

static QString joinChord(bool ctrl, bool alt, bool shift, bool super, const QString &key)
{
    if (key.isEmpty())
        return {};
    // macOS-style modifier glyphs in Tahoe order; Alt stays spelled out since the
    // Option glyph would misdescribe the Linux key.
    QString out;
    if (alt)
        out += QStringLiteral("Alt+");
    if (ctrl)
        out += QChar(0x2303); // ⌃
    if (shift)
        out += QChar(0x21E7); // ⇧
    if (super)
        out += QChar(0x2318); // ⌘
    return out + keyName(key);
}

QString dbusmenuShortcut(const QStringList &keys)
{
    bool ctrl = false, alt = false, shift = false, super = false;
    QString key;
    for (const QString &k : keys) {
        if (k == QLatin1String("Control") || k == QLatin1String("Ctrl"))
            ctrl = true;
        else if (k == QLatin1String("Alt"))
            alt = true;
        else if (k == QLatin1String("Shift"))
            shift = true;
        else if (k == QLatin1String("Super") || k == QLatin1String("Meta"))
            super = true;
        else
            key = k;
    }
    return joinChord(ctrl, alt, shift, super, key);
}

QString gtkAccel(const QString &accel)
{
    bool ctrl = false, alt = false, shift = false, super = false;
    qsizetype i = 0;
    while (i < accel.size() && accel.at(i) == QLatin1Char('<')) {
        const qsizetype end = accel.indexOf(QLatin1Char('>'), i);
        if (end < 0)
            break;
        const QString mod = accel.mid(i + 1, end - i - 1).toLower();
        if (mod == QLatin1String("primary") || mod == QLatin1String("control") || mod == QLatin1String("ctrl") || mod == QLatin1String("ctl"))
            ctrl = true;
        else if (mod == QLatin1String("alt") || mod == QLatin1String("mod1"))
            alt = true;
        else if (mod == QLatin1String("shift") || mod == QLatin1String("shft"))
            shift = true;
        else if (mod == QLatin1String("super") || mod == QLatin1String("meta") || mod == QLatin1String("mod4"))
            super = true;
        i = end + 1;
    }
    return joinChord(ctrl, alt, shift, super, accel.mid(i));
}

}

AppMenuItem::AppMenuItem(AppMenuModel *model, QObject *parent)
    : QObject(parent)
    , m_model(model)
{
}

QQmlListProperty<AppMenuItem> AppMenuItem::childList()
{
    return QQmlListProperty<AppMenuItem>(this, &m_children);
}

void AppMenuItem::activate()
{
    if (m_model)
        m_model->activateItem(this);
}

void AppMenuItem::aboutToShow()
{
    if (m_model)
        m_model->aboutToShowItem(this);
}

bool AppMenuItem::assign(const AppMenuNode &node)
{
    const bool same = m_node.label == node.label && m_node.mnemonicIndex == node.mnemonicIndex
        && m_node.enabled == node.enabled && m_node.visible == node.visible
        && m_node.separator == node.separator && m_node.toggleType == node.toggleType
        && m_node.toggleState == node.toggleState && m_node.shortcut == node.shortcut
        && m_node.iconName == node.iconName && m_node.submenu == node.submenu;
    m_node = node;
    m_node.children.clear();
    if (!same)
        emit changed();
    return !same;
}

bool AppMenuItem::setChildItems(const QList<AppMenuItem *> &children)
{
    if (m_children == children)
        return false;
    const bool hadChildren = hasChildren();
    m_children = children;
    emit childrenChanged();
    if (hadChildren != hasChildren())
        emit changed();
    return true;
}

AppMenuModel::AppMenuModel(QObject *parent)
    : QObject(parent)
{
    // Coalesce the per-property writes of one QML source change into one reconnect.
    m_reconnect.setSingleShot(true);
    m_reconnect.setInterval(0);
    connect(&m_reconnect, &QTimer::timeout, this, &AppMenuModel::reconnect);
}

AppMenuModel::~AppMenuModel()
{
    delete m_backend;
}

QQmlListProperty<AppMenuItem> AppMenuModel::itemList()
{
    return QQmlListProperty<AppMenuItem>(this, &m_roots);
}

void AppMenuModel::setSource(QString &field, const QString &value)
{
    if (field == value)
        return;
    field = value;
    emit sourceChanged();
    m_reconnect.start();
}

void AppMenuModel::reconnect()
{
    delete m_backend;
    m_backend = nullptr;
    apply({});

    if (m_service.isEmpty())
        return;
    if (m_type == QLatin1String("dbusmenu") && !m_path.isEmpty())
        m_backend = new DBusMenuBackend(m_service, m_path);
    else if (m_type == QLatin1String("gmenu") && (!m_menubarPath.isEmpty() || !m_appMenuPath.isEmpty())) {
        const QString appName = m_appId.section(QLatin1Char('.'), -1);
        m_backend = new GMenuBackend(m_service, { m_menubarPath, m_appMenuPath,
                                                  appName.isEmpty() ? QStringLiteral("Application") : appName,
                                                  m_applicationPath, m_windowPath });
    }
    else if (!m_type.isEmpty())
        qCInfo(lcAppMenu) << "unusable menu source" << m_type << m_service << m_path << m_menubarPath;
    if (!m_backend)
        return;
    m_backend->publish = [this](const QList<AppMenuNode> &roots) { apply(roots); };
    m_backend->start();
}

void AppMenuModel::collect(const QList<AppMenuItem *> &items, QHash<QString, AppMenuItem *> &into) const
{
    for (AppMenuItem *item : items) {
        into.insert(item->key(), item);
        collect(item->childItems(), into);
    }
}

QList<AppMenuItem *> AppMenuModel::reconcile(const QList<AppMenuNode> &nodes, QObject *parent,
                                             QHash<QString, AppMenuItem *> &old, bool *changed)
{
    QList<AppMenuItem *> out;
    out.reserve(nodes.size());
    for (const AppMenuNode &node : nodes) {
        AppMenuItem *item = old.take(node.key);
        if (!item) {
            item = new AppMenuItem(this, parent);
            *changed = true;
        } else if (item->parent() != parent) {
            item->setParent(parent);
        }
        if (item->assign(node))
            *changed = true;
        if (item->setChildItems(reconcile(node.children, item, old, changed)))
            *changed = true;
        out.append(item);
    }
    return out;
}

void AppMenuModel::apply(const QList<AppMenuNode> &roots)
{
    QHash<QString, AppMenuItem *> old;
    collect(m_roots, old);
    bool changed = false;
    const QList<AppMenuItem *> next = reconcile(roots, this, old, &changed);
    for (AppMenuItem *stale : std::as_const(old)) {
        // Reused descendants were reparented above, so this drops only stale entries.
        stale->setParent(nullptr);
        stale->deleteLater();
        changed = true;
    }
    if (next != m_roots) {
        m_roots = next;
        emit itemsChanged();
        changed = true;
    }
    if (changed) {
        ++m_revision;
        emit revisionChanged();
    }
}

void AppMenuModel::activateItem(AppMenuItem *item)
{
    if (m_backend && item && item->isEnabled() && !item->isSeparator())
        m_backend->activate(item->ref());
}

void AppMenuModel::aboutToShowItem(AppMenuItem *item)
{
    if (m_backend && item)
        m_backend->aboutToShow(item->ref());
}
