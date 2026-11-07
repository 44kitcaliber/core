#include "SystemInhibitor.h"

#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusUnixFileDescriptor>
#include <QLoggingCategory>

Q_LOGGING_CATEGORY(lcSystemInhibitor, "lerp.system.inhibitor", QtInfoMsg)

SystemInhibitor::SystemInhibitor(QObject *parent)
    : QObject(parent)
{
}

SystemInhibitor::~SystemInhibitor()
{
    drop();
}

QString SystemInhibitor::what() { return QStringLiteral("idle:sleep"); }
QString SystemInhibitor::who() { return QStringLiteral("Lerp"); }
QString SystemInhibitor::why() { return QStringLiteral("Keep Awake"); }

void SystemInhibitor::setActive(bool active)
{
    if (m_active == active)
        return;

    if (active) {
        m_active = true;
        m_error.clear();
        acquire();
    } else {
        drop();
        m_active = false;
    }

    emit activeChanged();
}

void SystemInhibitor::acquire()
{
    drop();

    QDBusMessage message = QDBusMessage::createMethodCall(
        QStringLiteral("org.freedesktop.login1"), QStringLiteral("/org/freedesktop/login1"),
        QStringLiteral("org.freedesktop.login1.Manager"), QStringLiteral("Inhibit"));
    message << what() << who() << why() << QStringLiteral("block");

    QDBusConnection bus = qEnvironmentVariable("LERP_LOGIND_BUS") == QLatin1String("session")
        ? QDBusConnection::sessionBus()
        : QDBusConnection::systemBus();
    const QDBusMessage reply = bus.call(message, QDBus::Block, 3000);
    if (reply.type() != QDBusMessage::ReplyMessage) {
        fail(reply.errorMessage().isEmpty() ? reply.errorName() : reply.errorMessage());
        return;
    }

    const QVariant value = reply.arguments().value(0);
    if (!value.canConvert<QDBusUnixFileDescriptor>()) {
        fail(QStringLiteral("logind returned no inhibitor file descriptor"));
        return;
    }
    m_fd = value.value<QDBusUnixFileDescriptor>();
    if (!m_fd.isValid()) {
        fail(QStringLiteral("logind returned an invalid inhibitor file descriptor"));
        return;
    }
    qCInfo(lcSystemInhibitor) << "holding logind inhibitor" << what();
}

void SystemInhibitor::drop()
{
    if (m_fd.isValid())
        qCInfo(lcSystemInhibitor) << "releasing logind inhibitor";
    m_fd = QDBusUnixFileDescriptor();
}

void SystemInhibitor::fail(const QString &message)
{
    qCInfo(lcSystemInhibitor) << "logind inhibitor failed:" << message;
    drop();
    m_active = false;
    if (m_error != message) {
        m_error = message;
        emit errorChanged();
    }
    emit activeChanged();
}
