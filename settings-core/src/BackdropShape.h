#pragma once

#include <QColor>
#include <QPointer>
#include <QQuickItem>
#include <QQuickWindow>
#include <QtQml/qqmlregistration.h>

// LerpSystem.BackdropShape: registers an item's scene bounds, corner radius,
// and opacity with the window's lerp-blur-v1 surface controller.
class BackdropShape : public QQuickItem
{
    Q_OBJECT
    QML_ELEMENT

    Q_PROPERTY(bool available READ isAvailable CONSTANT)
    Q_PROPERTY(bool active READ active WRITE setActive NOTIFY activeChanged)
    Q_PROPERTY(qreal radius READ radius WRITE setRadius NOTIFY radiusChanged)
    Q_PROPERTY(QString variant READ variant WRITE setVariant NOTIFY variantChanged)
    Q_PROPERTY(qreal strength READ strength WRITE setStrength NOTIFY strengthChanged)
    // Material overrides (lerp-blur-v1 v2 set_material). Negative numbers and an invalid or
    // transparent tintColor inherit the compositor's decoration:lerp_liquid values.
    Q_PROPERTY(qreal tint READ tint WRITE setTint NOTIFY materialChanged)
    Q_PROPERTY(QColor tintColor READ tintColor WRITE setTintColor NOTIFY materialChanged)
    Q_PROPERTY(qreal saturation READ saturation WRITE setSaturation NOTIFY materialChanged)
    Q_PROPERTY(qreal rim READ rim WRITE setRim NOTIFY materialChanged)
    Q_PROPERTY(qreal grain READ grain WRITE setGrain NOTIFY materialChanged)
    Q_PROPERTY(qreal bezel READ bezel WRITE setBezel NOTIFY materialChanged)
    // Lens overrides (lerp-blur-v1 v2 set_lens), in item pixels like bezel; negative inherits.
    // profile: "inherit", "convex" or "squircle".
    Q_PROPERTY(qreal blur READ blur WRITE setBlur NOTIFY materialChanged)
    Q_PROPERTY(qreal thickness READ thickness WRITE setThickness NOTIFY materialChanged)
    Q_PROPERTY(qreal dispersion READ dispersion WRITE setDispersion NOTIFY materialChanged)
    Q_PROPERTY(QString profile READ profile WRITE setProfile NOTIFY materialChanged)
    Q_PROPERTY(bool materialSupported READ materialSupported CONSTANT)

public:
    explicit BackdropShape(QQuickItem *parent = nullptr);
    ~BackdropShape() override;

    static bool protocolAvailable();
    bool isAvailable() const { return m_available; }

    bool active() const { return m_active; }
    void setActive(bool on);

    qreal radius() const { return m_radius; }
    void setRadius(qreal r);

    QString variant() const { return m_variant; }
    void setVariant(const QString &name);
    quint32 variantCode() const { return m_variantCode; }

    qreal strength() const { return m_strength; }
    void setStrength(qreal value);

    static bool protocolMaterialSupported();
    bool materialSupported() const { return protocolMaterialSupported(); }
    qreal tint() const { return m_tint; }
    void setTint(qreal value);
    QColor tintColor() const { return m_tintColor; }
    void setTintColor(const QColor &value);
    qreal saturation() const { return m_saturation; }
    void setSaturation(qreal value);
    qreal rim() const { return m_rim; }
    void setRim(qreal value);
    qreal grain() const { return m_grain; }
    void setGrain(qreal value);
    qreal bezel() const { return m_bezel; }
    void setBezel(qreal value);
    qreal blur() const { return m_blur; }
    void setBlur(qreal value);
    qreal thickness() const { return m_thickness; }
    void setThickness(qreal value);
    qreal dispersion() const { return m_dispersion; }
    void setDispersion(qreal value);
    QString profile() const { return m_profile; }
    void setProfile(const QString &name);
    quint32 profileCode() const { return m_profileCode; }

signals:
    void activeChanged();
    void radiusChanged();
    void variantChanged();
    void strengthChanged();
    void materialChanged();

protected:
    void itemChange(ItemChange change, const ItemChangeData &value) override;
    void geometryChange(const QRectF &newGeometry, const QRectF &oldGeometry) override;

private:
    void syncRegistration();
    void notifyHostDirty();
    void setMaterialValue(qreal &field, qreal value);

    bool m_available = false;
    bool m_active = true;
    qreal m_radius = 0.0;
    QString m_variant = QStringLiteral("default");
    quint32 m_variantCode = 0;
    qreal m_strength = 1.0;
    qreal m_tint = -1.0;
    QColor m_tintColor;
    qreal m_saturation = -1.0;
    qreal m_rim = -1.0;
    qreal m_grain = -1.0;
    qreal m_bezel = -1.0;
    qreal m_blur = -1.0;
    qreal m_thickness = -1.0;
    qreal m_dispersion = -1.0;
    QString m_profile = QStringLiteral("inherit");
    quint32 m_profileCode = 0;
    QPointer<QQuickWindow> m_registeredWindow;
};
