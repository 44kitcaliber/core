#pragma once

#include <QObject>
#include <QString>
#include <QtQml/qqmlregistration.h>

// LerpSystem.HyprlandRequest: synchronous request to Hyprland's IPC socket.
class HyprlandRequest : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON

public:
    explicit HyprlandRequest(QObject *parent = nullptr);

    Q_INVOKABLE QString request(const QString &socketPath, const QString &command);
};
