#pragma once

#include <QObject>
#include <QtQml/qqmlregistration.h>

struct wl_keyboard;

// LerpSystem.CapsLock: tracks the Wayland keyboard Caps Lock modifier without polling.
class CapsLock : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON
    Q_PROPERTY(bool available READ isAvailable CONSTANT)
    Q_PROPERTY(bool active READ isActive NOTIFY activeChanged)

public:
    explicit CapsLock(QObject *parent = nullptr);
    ~CapsLock() override;

    bool isAvailable() const { return m_available; }
    bool isActive() const { return m_active; }

    // xkb's real modifiers have fixed indices; Lock (Caps Lock) is bit 1.
    static constexpr bool isCapsLocked(quint32 lockedModifiers) noexcept
    {
        return (lockedModifiers & (1u << 1)) != 0;
    }

signals:
    void activeChanged();

private:
    void setActive(bool active);

    wl_keyboard *m_keyboard = nullptr;
    bool m_available = false;
    bool m_active = false;
};
