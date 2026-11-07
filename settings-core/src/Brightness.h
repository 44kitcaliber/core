#pragma once

#include <QObject>
#include <QString>
#include <QtQml/qqmlregistration.h>

class QFileSystemWatcher;
class QTimer;

// Read-only reporter for the laptop panel's sysfs backlight level.
// Watches the backlight root and active device attributes via QFileSystemWatcher
// (coalesced 50 ms) and also supports synchronous refresh().
class Brightness : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON

    Q_PROPERTY(bool available READ available NOTIFY changed)
    Q_PROPERTY(QString device READ device NOTIFY changed)
    Q_PROPERTY(int percent READ percent NOTIFY changed)
    Q_PROPERTY(qreal value READ value NOTIFY changed)

public:
    explicit Brightness(QObject *parent = nullptr);

    bool available() const;
    QString device() const;
    int percent() const;
    qreal value() const;

    Q_INVOKABLE void refresh();

signals:
    void changed();

private:
    void readBacklight();
    void armWatch();

    QFileSystemWatcher *m_watcher = nullptr;
    QTimer *m_coalesce = nullptr;

    bool m_available = false;
    QString m_device;
    int m_percent = 0;
};
