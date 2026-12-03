#include "CapsLock.h"

#ifdef LERP_HAVE_WAYLAND_CLIENT
#include <QGuiApplication>
#include <unistd.h>
#include <wayland-client.h>
#endif

#ifdef LERP_HAVE_WAYLAND_CLIENT
namespace {

void handleKeymap(void *, wl_keyboard *, uint32_t, int32_t fd, uint32_t)
{
    ::close(fd);
}

void handleEnter(void *, wl_keyboard *, uint32_t, wl_surface *, wl_array *) {}
void handleLeave(void *, wl_keyboard *, uint32_t, wl_surface *) {}
void handleKey(void *, wl_keyboard *, uint32_t, uint32_t, uint32_t, uint32_t) {}
void handleRepeatInfo(void *, wl_keyboard *, int32_t, int32_t) {}

} // namespace
#endif

CapsLock::CapsLock(QObject *parent)
    : QObject(parent)
{
#ifdef LERP_HAVE_WAYLAND_CLIENT
    if (!qGuiApp)
        return;
    auto *wayland = qGuiApp->nativeInterface<QNativeInterface::QWaylandApplication>();
    // Asking a seat without a keyboard for one is a fatal Wayland protocol error.
    if (!wayland || !wayland->seat() || !wayland->keyboard())
        return;

    static const wl_keyboard_listener listener = {
        handleKeymap,
        handleEnter,
        handleLeave,
        handleKey,
        [](void *data, wl_keyboard *, uint32_t, uint32_t, uint32_t, uint32_t locked, uint32_t) {
            static_cast<CapsLock *>(data)->setActive(isCapsLocked(locked));
        },
        handleRepeatInfo,
    };

    m_keyboard = wl_seat_get_keyboard(wayland->seat());
    if (m_keyboard) {
        wl_keyboard_add_listener(m_keyboard, &listener, this);
        m_available = true;
    }
#endif
}

CapsLock::~CapsLock()
{
#ifdef LERP_HAVE_WAYLAND_CLIENT
    if (m_keyboard)
        wl_keyboard_destroy(m_keyboard);
#endif
}

void CapsLock::setActive(bool active)
{
    if (m_active == active)
        return;
    m_active = active;
    emit activeChanged();
}
