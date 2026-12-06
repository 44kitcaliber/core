#include "BackdropShape.h"

#include <QEvent>
#include <QGuiApplication>
#include <QHash>
#include <QMutex>
#include <QPlatformSurfaceEvent>
#include <QRectF>
#include <algorithm>
#include <cmath>
#include <vector>

#if defined(LERP_HAVE_WAYLAND_CLIENT) && defined(LERP_HAVE_BLUR_PROTOCOL)
#include <qpa/qplatformnativeinterface.h>
#include <wayland-client.h>
#include <cstring>
#include "lerp-blur-v1-client-protocol.h"
#endif

namespace {

constexpr size_t kMaxShapes = 24;

bool approxEq(double a, double b)
{
    return std::abs(a - b) < 1e-2;
}

struct SampledShape {
    double x = 0.0;
    double y = 0.0;
    double width = 0.0;
    double height = 0.0;
    double radius = 0.0;
    double alpha = 1.0;
    // set_material arguments; -1 / 0 alpha inherit
    double tint = -1.0;
    quint32 tintColor = 0;
    double saturation = -1.0;
    double rim = -1.0;
    double grain = -1.0;
    double bezel = -1.0;
    // set_lens arguments; -1 / profile 0 inherit
    double blur = -1.0;
    double thickness = -1.0;
    double dispersion = -1.0;
    quint32 profile = 0;

    bool operator==(const SampledShape &o) const
    {
        return approxEq(x, o.x)
            && approxEq(y, o.y)
            && approxEq(width, o.width)
            && approxEq(height, o.height)
            && approxEq(radius, o.radius)
            && approxEq(alpha, o.alpha)
            && approxEq(tint, o.tint)
            && tintColor == o.tintColor
            && approxEq(saturation, o.saturation)
            && approxEq(rim, o.rim)
            && approxEq(grain, o.grain)
            && approxEq(bezel, o.bezel)
            && approxEq(blur, o.blur)
            && approxEq(thickness, o.thickness)
            && approxEq(dispersion, o.dispersion)
            && profile == o.profile;
    }
};

#if defined(LERP_HAVE_WAYLAND_CLIENT) && defined(LERP_HAVE_BLUR_PROTOCOL)

struct BlurGlobal {
    wl_display *display = nullptr;
    lerp_blur_manager_v1 *manager = nullptr;
    uint32_t version = 0;
    bool initialized = false;
};

BlurGlobal &blurGlobal()
{
    static BlurGlobal g;
    return g;
}

void onRegistryGlobal(void *data, wl_registry *registry, uint32_t name, const char *interface, uint32_t version)
{
    auto *g = static_cast<BlurGlobal *>(data);
    if (!g->manager && std::strcmp(interface, lerp_blur_manager_v1_interface.name) == 0) {
        g->version = std::min<uint32_t>(version, 2u);
        g->manager = static_cast<lerp_blur_manager_v1 *>(
            wl_registry_bind(registry, name, &lerp_blur_manager_v1_interface, g->version));
    }
}

void onRegistryGlobalRemove(void *, wl_registry *, uint32_t) {}

bool ensureBlurManager()
{
    auto &g = blurGlobal();
    if (g.initialized)
        return g.manager != nullptr;
    g.initialized = true;

    if (!qGuiApp)
        return false;
    auto *wayland = qGuiApp->nativeInterface<QNativeInterface::QWaylandApplication>();
    if (!wayland || !wayland->display())
        return false;

    g.display = wayland->display();
    wl_registry *registry = wl_display_get_registry(g.display);
    if (!registry)
        return false;

    static const wl_registry_listener listener = {
        onRegistryGlobal,
        onRegistryGlobalRemove,
    };
    wl_registry_add_listener(registry, &listener, &g);
    wl_display_roundtrip(g.display);
    wl_registry_destroy(registry);

    QObject::connect(qGuiApp, &QCoreApplication::aboutToQuit, qGuiApp, []() {
        auto &bg = blurGlobal();
        if (bg.manager) {
            lerp_blur_manager_v1_destroy(bg.manager);
            bg.manager = nullptr;
        }
    });

    return g.manager != nullptr;
}

wl_surface *surfaceForWindow(QWindow *window)
{
    if (!window || !qGuiApp)
        return nullptr;
    auto *pni = QGuiApplication::platformNativeInterface();
    if (!pni)
        return nullptr;
    return static_cast<wl_surface *>(pni->nativeResourceForWindow(QByteArrayLiteral("surface"), window));
}

quint32 encodeVariant(const QString &name)
{
    const QString v = name.trimmed().toLower();
    if (v.isEmpty() || v == QLatin1String("default"))
        return LERP_BLUR_SURFACE_V1_VARIANT_DEFAULT;
    if (v == QLatin1String("none"))
        return LERP_BLUR_SURFACE_V1_VARIANT_NONE;
    if (v == QLatin1String("kawase") || v == QLatin1String("dual_kawase"))
        return LERP_BLUR_SURFACE_V1_VARIANT_KAWASE;
    if (v == QLatin1String("frost"))
        return LERP_BLUR_SURFACE_V1_VARIANT_FROST;
    if (v == QLatin1String("ripple"))
        return LERP_BLUR_SURFACE_V1_VARIANT_RIPPLE;
    if (v == QLatin1String("drops"))
        return LERP_BLUR_SURFACE_V1_VARIANT_DROPS;
    if (v == QLatin1String("water"))
        return LERP_BLUR_SURFACE_V1_VARIANT_WATER;
    if (v == QLatin1String("fluid_jar"))
        return LERP_BLUR_SURFACE_V1_VARIANT_FLUID_JAR;
    if (v == QLatin1String("prism"))
        return LERP_BLUR_SURFACE_V1_VARIANT_PRISM;
    if (v == QLatin1String("heat_shimmer"))
        return LERP_BLUR_SURFACE_V1_VARIANT_HEAT_SHIMMER;
    if (v == QLatin1String("acrylic"))
        return LERP_BLUR_SURFACE_V1_VARIANT_ACRYLIC;
    if (v == QLatin1String("aurora"))
        return LERP_BLUR_SURFACE_V1_VARIANT_AURORA;
    if (v == QLatin1String("haze"))
        return LERP_BLUR_SURFACE_V1_VARIANT_HAZE;
    if (v == QLatin1String("liquid"))
        return LERP_BLUR_SURFACE_V1_VARIANT_LIQUID;
    return LERP_BLUR_SURFACE_V1_VARIANT_DEFAULT;
}

bool blurMaterialSupported()
{
    return ensureBlurManager() && blurGlobal().version >= LERP_BLUR_SURFACE_V1_SET_MATERIAL_SINCE_VERSION;
}

#else

bool ensureBlurManager() { return false; }
bool blurMaterialSupported() { return false; }
quint32 encodeVariant(const QString &) { return 0; }

#endif

class WindowBackdropHost : public QObject
{
public:
    static WindowBackdropHost *forWindow(QQuickWindow *win, bool create)
    {
        if (!win)
            return nullptr;
        auto &map = hosts();
        auto it = map.find(win);
        if (it != map.end())
            return it.value();
        if (!create)
            return nullptr;
        auto *host = new WindowBackdropHost(win);
        map.insert(win, host);
        return host;
    }

    void addShape(BackdropShape *shape)
    {
        QMutexLocker locker(&m_mutex);
        if (!m_shapes.contains(shape))
            m_shapes.append(shape);
        locker.unlock();
        scheduleUpdate();
    }

    void removeShape(BackdropShape *shape)
    {
        QMutexLocker locker(&m_mutex);
        m_shapes.removeOne(shape);
        locker.unlock();
        scheduleUpdate();
    }

    void markDirty()
    {
        scheduleUpdate();
    }

    bool eventFilter(QObject *watched, QEvent *event) override
    {
        if (watched == m_window && event->type() == QEvent::PlatformSurface) {
            auto *pe = static_cast<QPlatformSurfaceEvent *>(event);
            if (pe->surfaceEventType() == QPlatformSurfaceEvent::SurfaceAboutToBeDestroyed) {
                destroyBlurSurface();
            } else if (pe->surfaceEventType() == QPlatformSurfaceEvent::SurfaceCreated) {
                markDirty();
            }
        }
        return QObject::eventFilter(watched, event);
    }

    ~WindowBackdropHost() override
    {
        hosts().remove(m_window);
        if (m_window) {
            m_window->removeEventFilter(this);
            disconnect(m_window, nullptr, this, nullptr);
        }
        destroyBlurSurface();
    }

private:
    explicit WindowBackdropHost(QQuickWindow *win)
        : QObject(win)
        , m_window(win)
    {
        m_window->installEventFilter(this);
        // DirectConnection runs during sync after polishItems() and before swap.
        connect(m_window, &QQuickWindow::beforeSynchronizing, this, &WindowBackdropHost::syncOnRenderThread, Qt::DirectConnection);
        connect(m_window, &QQuickWindow::sceneGraphInvalidated, this, &WindowBackdropHost::destroyBlurSurface, Qt::DirectConnection);
    }

    static QHash<QQuickWindow *, WindowBackdropHost *> &hosts()
    {
        static QHash<QQuickWindow *, WindowBackdropHost *> h;
        return h;
    }

    void scheduleUpdate()
    {
        if (m_window)
            m_window->update();
    }

    std::vector<SampledShape> sampleLocked() const
    {
        std::vector<SampledShape> out;
        if (!m_window)
            return out;

        const QRectF winRect(0.0, 0.0, m_window->width(), m_window->height());
        out.reserve(std::min<size_t>(static_cast<size_t>(m_shapes.size()), kMaxShapes));

        for (BackdropShape *shape : m_shapes) {
            if (out.size() >= kMaxShapes)
                break;
            if (!shape || !shape->active())
                continue;

            const double w = shape->width();
            const double h = shape->height();
            if (!(w > 0.0 && h > 0.0))
                continue;

            double effOpacity = 1.0;
            for (const QQuickItem *cur = shape; cur; cur = cur->parentItem()) {
                if (!cur->isVisible()) {
                    effOpacity = 0.0;
                    break;
                }
                effOpacity *= cur->opacity();
                if (effOpacity <= 0.01)
                    break;
            }
            if (effOpacity <= 0.01)
                continue;

            const QPointF p0 = shape->mapToScene(QPointF(0.0, 0.0));
            const QPointF p1 = shape->mapToScene(QPointF(w, h));
            QRectF sceneRect(
                std::min(p0.x(), p1.x()),
                std::min(p0.y(), p1.y()),
                std::abs(p1.x() - p0.x()),
                std::abs(p1.y() - p0.y()));
            if (!(sceneRect.width() > 0.0 && sceneRect.height() > 0.0))
                continue;

            const double scaleAvg = 0.5 * ((sceneRect.width() / w) + (sceneRect.height() / h));
            double effRadius = std::max(0.0, shape->radius() * scaleAvg);

            for (const QQuickItem *cur = shape->parentItem(); cur; cur = cur->parentItem()) {
                if (cur->clip() && cur->width() > 0.0 && cur->height() > 0.0) {
                    const QPointF c0 = cur->mapToScene(QPointF(0.0, 0.0));
                    const QPointF c1 = cur->mapToScene(QPointF(cur->width(), cur->height()));
                    const QRectF clipRect(
                        std::min(c0.x(), c1.x()),
                        std::min(c0.y(), c1.y()),
                        std::abs(c1.x() - c0.x()),
                        std::abs(c1.y() - c0.y()));
                    sceneRect = sceneRect.intersected(clipRect);
                    if (sceneRect.isEmpty())
                        break;
                }
            }
            if (sceneRect.isEmpty())
                continue;

            if (winRect.width() > 0.0 && winRect.height() > 0.0 && !sceneRect.intersects(winRect))
                continue;

            SampledShape sh;
            sh.tint = shape->tint();
            sh.tintColor = shape->tintColor().isValid() ? shape->tintColor().rgba() : 0u;
            sh.saturation = shape->saturation();
            sh.rim = shape->rim();
            sh.grain = shape->grain();
            sh.bezel = shape->bezel() >= 0.0 ? shape->bezel() * scaleAvg : -1.0;
            sh.blur = shape->blur() >= 0.0 ? shape->blur() * scaleAvg : -1.0;
            sh.thickness = shape->thickness() >= 0.0 ? shape->thickness() * scaleAvg : -1.0;
            sh.dispersion = shape->dispersion();
            sh.profile = shape->profileCode();
            sh.x = sceneRect.x();
            sh.y = sceneRect.y();
            sh.width = sceneRect.width();
            sh.height = sceneRect.height();
            sh.radius = effRadius;
            sh.alpha = std::clamp(effOpacity, 0.0, 1.0);
            out.push_back(sh);
        }

        return out;
    }

    void syncOnRenderThread()
    {
#if defined(LERP_HAVE_WAYLAND_CLIENT) && defined(LERP_HAVE_BLUR_PROTOCOL)
        auto &g = blurGlobal();
        if (!g.manager || !m_window)
            return;

        QMutexLocker locker(&m_mutex);
        wl_surface *surf = surfaceForWindow(m_window);
        if (!surf)
            return;

        const std::vector<SampledShape> current = sampleLocked();
        if (!m_hasSent && current.empty())
            return;

        if (surf != m_boundSurface) {
            if (m_blurSurface) {
                lerp_blur_surface_v1_destroy(m_blurSurface);
                m_blurSurface = nullptr;
            }
            m_boundSurface = surf;
            m_blurSurface = lerp_blur_manager_v1_get_blur(g.manager, surf);
            m_hasSent = false;
        }

        if (!m_blurSurface)
            return;

        quint32 resolvedVariant = LERP_BLUR_SURFACE_V1_VARIANT_DEFAULT;
        double resolvedStrength = 1.0;
        for (BackdropShape *shape : m_shapes) {
            if (!shape || !shape->active())
                continue;
            if (resolvedVariant == LERP_BLUR_SURFACE_V1_VARIANT_DEFAULT && shape->variantCode() != LERP_BLUR_SURFACE_V1_VARIANT_DEFAULT)
                resolvedVariant = shape->variantCode();
            if (shape->strength() < resolvedStrength)
                resolvedStrength = shape->strength();
        }

        if (m_hasSent && current == m_lastSent && resolvedVariant == m_lastVariant && approxEq(resolvedStrength, m_lastStrength))
            return;

        lerp_blur_surface_v1_set_variant(m_blurSurface, resolvedVariant);
        lerp_blur_surface_v1_set_mode(m_blurSurface, LERP_BLUR_SURFACE_V1_MODE_SHAPES);
        lerp_blur_surface_v1_set_strength(m_blurSurface, wl_fixed_from_double(resolvedStrength));
        lerp_blur_surface_v1_clear_shapes(m_blurSurface);
        const bool material = lerp_blur_surface_v1_get_version(m_blurSurface) >= LERP_BLUR_SURFACE_V1_SET_MATERIAL_SINCE_VERSION;
        const bool lens = lerp_blur_surface_v1_get_version(m_blurSurface) >= LERP_BLUR_SURFACE_V1_SET_LENS_SINCE_VERSION;
        for (const SampledShape &sh : current) {
            if (material) {
                lerp_blur_surface_v1_set_material(
                    m_blurSurface,
                    wl_fixed_from_double(sh.tint),
                    sh.tintColor,
                    wl_fixed_from_double(sh.saturation),
                    wl_fixed_from_double(sh.rim),
                    wl_fixed_from_double(sh.grain),
                    wl_fixed_from_double(sh.bezel));
            }
            if (lens) {
                lerp_blur_surface_v1_set_lens(
                    m_blurSurface,
                    wl_fixed_from_double(sh.blur),
                    wl_fixed_from_double(sh.thickness),
                    wl_fixed_from_double(sh.dispersion),
                    sh.profile);
            }
            lerp_blur_surface_v1_add_shape(
                m_blurSurface,
                wl_fixed_from_double(sh.x),
                wl_fixed_from_double(sh.y),
                wl_fixed_from_double(sh.width),
                wl_fixed_from_double(sh.height),
                wl_fixed_from_double(sh.radius),
                wl_fixed_from_double(sh.alpha));
        }

        // Let eglSwapBuffers commit both the frame and pending blur state together.
        m_lastSent = current;
        m_lastVariant = resolvedVariant;
        m_lastStrength = resolvedStrength;
        m_hasSent = true;
#endif
    }

    void destroyBlurSurface()
    {
#if defined(LERP_HAVE_WAYLAND_CLIENT) && defined(LERP_HAVE_BLUR_PROTOCOL)
        QMutexLocker locker(&m_mutex);
        if (m_blurSurface) {
            lerp_blur_surface_v1_destroy(m_blurSurface);
            m_blurSurface = nullptr;
        }
        m_boundSurface = nullptr;
        m_hasSent = false;
        m_lastSent.clear();
#endif
    }

    QQuickWindow *m_window = nullptr;
    QMutex m_mutex;
    QList<BackdropShape *> m_shapes;
#if defined(LERP_HAVE_WAYLAND_CLIENT) && defined(LERP_HAVE_BLUR_PROTOCOL)
    wl_surface *m_boundSurface = nullptr;
    lerp_blur_surface_v1 *m_blurSurface = nullptr;
    std::vector<SampledShape> m_lastSent;
    quint32 m_lastVariant = 0;
    double m_lastStrength = 1.0;
    bool m_hasSent = false;
#endif
};

} // namespace

bool BackdropShape::protocolAvailable()
{
    return ensureBlurManager();
}

bool BackdropShape::protocolMaterialSupported()
{
    return blurMaterialSupported();
}

void BackdropShape::setMaterialValue(qreal &field, qreal value)
{
    const qreal v = value < 0.0 ? -1.0 : value;
    if (approxEq(field, v))
        return;
    field = v;
    notifyHostDirty();
    emit materialChanged();
}

void BackdropShape::setTint(qreal value) { setMaterialValue(m_tint, value); }
void BackdropShape::setSaturation(qreal value) { setMaterialValue(m_saturation, value); }
void BackdropShape::setRim(qreal value) { setMaterialValue(m_rim, value); }
void BackdropShape::setGrain(qreal value) { setMaterialValue(m_grain, value); }
void BackdropShape::setBezel(qreal value) { setMaterialValue(m_bezel, value); }
void BackdropShape::setBlur(qreal value) { setMaterialValue(m_blur, value); }
void BackdropShape::setThickness(qreal value) { setMaterialValue(m_thickness, value); }
void BackdropShape::setDispersion(qreal value) { setMaterialValue(m_dispersion, value); }

void BackdropShape::setProfile(const QString &name)
{
    // Codes follow lerp_blur_surface_v1.profile; unknown names inherit.
    const QString n = name.trimmed().toLower();
    const quint32 code = n == QLatin1String("convex") ? 1u : (n == QLatin1String("squircle") ? 2u : 0u);
    const QString canonical = code == 1u ? QStringLiteral("convex") : (code == 2u ? QStringLiteral("squircle") : QStringLiteral("inherit"));
    if (canonical == m_profile)
        return;
    m_profile = canonical;
    m_profileCode = code;
    notifyHostDirty();
    emit materialChanged();
}

void BackdropShape::setTintColor(const QColor &value)
{
    const QColor v = (value.isValid() && value.alpha() > 0) ? value : QColor();
    if (v == m_tintColor)
        return;
    m_tintColor = v;
    notifyHostDirty();
    emit materialChanged();
}

BackdropShape::BackdropShape(QQuickItem *parent)
    : QQuickItem(parent)
{
    m_available = protocolAvailable();
    connect(this, &QQuickItem::visibleChanged, this, &BackdropShape::notifyHostDirty);
    connect(this, &QQuickItem::opacityChanged, this, &BackdropShape::notifyHostDirty);
}

BackdropShape::~BackdropShape()
{
    if (m_registeredWindow) {
        if (auto *host = WindowBackdropHost::forWindow(m_registeredWindow, false))
            host->removeShape(this);
        m_registeredWindow = nullptr;
    }
}

void BackdropShape::setActive(bool on)
{
    if (m_active == on)
        return;
    m_active = on;
    syncRegistration();
    emit activeChanged();
}

void BackdropShape::setRadius(qreal r)
{
    const qreal clamped = std::max<qreal>(0.0, r);
    if (approxEq(m_radius, clamped))
        return;
    m_radius = clamped;
    notifyHostDirty();
    emit radiusChanged();
}

void BackdropShape::setVariant(const QString &name)
{
    const quint32 code = encodeVariant(name);
    if (m_variant == name && m_variantCode == code)
        return;
    m_variant = name;
    m_variantCode = code;
    notifyHostDirty();
    emit variantChanged();
}

void BackdropShape::setStrength(qreal value)
{
    const qreal clamped = std::clamp(value, 0.0, 1.0);
    if (approxEq(m_strength, clamped))
        return;
    m_strength = clamped;
    notifyHostDirty();
    emit strengthChanged();
}

void BackdropShape::itemChange(ItemChange change, const ItemChangeData &value)
{
    QQuickItem::itemChange(change, value);
    if (change == ItemSceneChange) {
        syncRegistration();
    } else if (change == ItemVisibleHasChanged || change == ItemOpacityHasChanged) {
        notifyHostDirty();
    }
}

void BackdropShape::geometryChange(const QRectF &newGeometry, const QRectF &oldGeometry)
{
    QQuickItem::geometryChange(newGeometry, oldGeometry);
    if (newGeometry != oldGeometry)
        notifyHostDirty();
}

void BackdropShape::syncRegistration()
{
    if (!m_available)
        return;

    QQuickWindow *wantWin = m_active ? window() : nullptr;
    if (m_registeredWindow == wantWin) {
        notifyHostDirty();
        return;
    }

    if (m_registeredWindow) {
        if (auto *oldHost = WindowBackdropHost::forWindow(m_registeredWindow, false))
            oldHost->removeShape(this);
        m_registeredWindow = nullptr;
    }

    if (wantWin) {
        if (auto *newHost = WindowBackdropHost::forWindow(wantWin, true)) {
            newHost->addShape(this);
            m_registeredWindow = wantWin;
        }
    }
}

void BackdropShape::notifyHostDirty()
{
    if (!m_available || !m_registeredWindow)
        return;
    if (auto *host = WindowBackdropHost::forWindow(m_registeredWindow, false))
        host->markDirty();
}
