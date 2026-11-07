#include "HyprlandRequest.h"

#include <QElapsedTimer>
#include <QLocalSocket>
#include <QLoggingCategory>

Q_LOGGING_CATEGORY(lcHyprlandRequest, "lerp.hyprland.request", QtInfoMsg)

HyprlandRequest::HyprlandRequest(QObject *parent)
    : QObject(parent)
{
}

QString HyprlandRequest::request(const QString &socketPath, const QString &command)
{
    if (socketPath.isEmpty()) {
        qCInfo(lcHyprlandRequest) << "Hyprland IPC socket path is empty";
        return {};
    }

    QLocalSocket socket;
    socket.connectToServer(socketPath);
    if (!socket.waitForConnected(1000)) {
        qCInfo(lcHyprlandRequest) << "cannot connect to" << socketPath << socket.errorString();
        return {};
    }

    socket.write(command.toUtf8());
    if (!socket.waitForBytesWritten(1000)) {
        qCInfo(lcHyprlandRequest) << "cannot write to" << socketPath << socket.errorString();
        return {};
    }

    QByteArray data;
    QElapsedTimer elapsed;
    elapsed.start();
    while (elapsed.elapsed() < 2000) {
        if (socket.bytesAvailable() > 0)
            data += socket.readAll();
        if (socket.state() == QLocalSocket::UnconnectedState)
            break;
        socket.waitForReadyRead(50);
    }
    if (socket.bytesAvailable() > 0)
        data += socket.readAll();

    if (data.isEmpty() && socket.state() != QLocalSocket::UnconnectedState) {
        qCInfo(lcHyprlandRequest) << "no reply from" << socketPath;
        return {};
    }
    socket.disconnectFromServer();

    return QString::fromUtf8(data).trimmed();
}
