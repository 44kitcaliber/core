#include "FileDrag.h"

#include <QDrag>
#include <QFileInfo>
#include <QFont>
#include <QFontMetrics>
#include <QGuiApplication>
#include <QIcon>
#include <QImage>
#include <QMimeData>
#include <QPainter>
#include <QPixmap>
#include <QUrl>
#include <QWindow>
#include <cmath>

namespace {

QPixmap loadIconPixmap(const QString &iconSource, int logicalSize, qreal dpr)
{
    if (iconSource.isEmpty())
        return {};

    const int px = qMax(1, qRound(logicalSize * dpr));
    QString path = iconSource;
    if (path.startsWith(QStringLiteral("file://")))
        path = QUrl(path).toLocalFile();

    QImage img(path);
    if (!img.isNull()) {
        QPixmap pm = QPixmap::fromImage(img.scaled(px, px, Qt::KeepAspectRatio, Qt::SmoothTransformation));
        pm.setDevicePixelRatio(dpr);
        return pm;
    }

    const QIcon icon = QIcon::fromTheme(iconSource);
    if (!icon.isNull())
        return icon.pixmap(QSize(logicalSize, logicalSize), dpr);

    return {};
}

} // namespace

FileDrag::FileDrag(QObject *parent)
    : QObject(parent)
{
}

std::unique_ptr<QMimeData> FileDrag::buildMimeData(const QStringList &paths, const QString &internalTag)
{
    QList<QUrl> urls;
    urls.reserve(paths.size());
    QByteArray gnomeCopied("copy");
    QStringList plainPaths;
    plainPaths.reserve(paths.size());

    for (const QString &raw : paths) {
        if (raw.isEmpty())
            continue;
        const QString abs = QFileInfo(raw).absoluteFilePath();
        const QUrl url = QUrl::fromLocalFile(abs);
        urls.append(url);
        gnomeCopied.append('\n');
        gnomeCopied.append(url.toEncoded());
        plainPaths.append(abs);
    }

    if (urls.isEmpty())
        return nullptr;

    auto mime = std::make_unique<QMimeData>();
    mime->setUrls(urls);
    mime->setData(QStringLiteral("x-special/gnome-copied-files"), gnomeCopied);
    mime->setText(plainPaths.join(QLatin1Char('\n')));
    if (!internalTag.isEmpty())
        mime->setData(QString::fromLatin1(InternalMimeType), internalTag.toUtf8());
    return mime;
}

QPixmap FileDrag::renderDragPixmap(const QStringList &paths, const QString &iconSource, int iconSize, qreal dpr)
{
    const qreal scale = (dpr > 0.0) ? qBound(1.0, dpr, 4.0) : 1.0;
    const int s = qBound(24, iconSize, 128);
    const int pad = 12;
    const int logicalCanvas = s + pad * 2;
    const int physCanvas = qRound(logicalCanvas * scale);

    QPixmap pm(physCanvas, physCanvas);
    pm.setDevicePixelRatio(scale);
    pm.fill(Qt::transparent);

    QPainter p(&pm);
    p.setRenderHint(QPainter::Antialiasing, true);
    p.setRenderHint(QPainter::SmoothPixmapTransform, true);

    const QPixmap base = loadIconPixmap(iconSource, s, scale);
    const QSizeF baseLogical = base.isNull() ? QSizeF(s, s) : (QSizeF(base.size()) / base.devicePixelRatio());
    const int count = paths.size();

    // Subtle stacked card behind primary icon for multi-item drags.
    if (count > 1) {
        p.save();
        p.setOpacity(0.55);
        p.translate(pad + 5, pad - 4);
        if (!base.isNull()) {
            p.drawPixmap(QPointF((s - baseLogical.width()) / 2.0, (s - baseLogical.height()) / 2.0), base);
        } else {
            p.setPen(Qt::NoPen);
            p.setBrush(QColor(220, 225, 235, 190));
            p.drawRoundedRect(QRectF(4, 4, s - 8, s - 8), 10, 10);
        }
        p.restore();
    }

    // Primary icon at translucent macOS drag opacity.
    p.save();
    p.setOpacity(0.88);
    if (!base.isNull()) {
        p.drawPixmap(QPointF(pad + (s - baseLogical.width()) / 2.0, pad + (s - baseLogical.height()) / 2.0), base);
    } else {
        p.setPen(QPen(QColor(255, 255, 255, 90), 1.5));
        p.setBrush(QColor(70, 130, 230, 210));
        p.drawRoundedRect(QRectF(pad + 4, pad + 4, s - 8, s - 8), 12, 12);
    }
    p.restore();

    // Multi-item count pill badge in top-right corner.
    if (count > 1) {
        const QString label = QString::number(count);
        QFont f = QGuiApplication::font();
        f.setPixelSize(12);
        f.setBold(true);
        p.setFont(f);
        const QFontMetrics fm(f);
        const int bw = qMax(20, fm.horizontalAdvance(label) + 10);
        const int bh = 20;
        const QRectF pill(logicalCanvas - bw - 2, 2, bw, bh);

        p.setPen(QPen(QColor(255, 255, 255, 220), 1.2));
        p.setBrush(QColor(255, 59, 48, 245));
        p.drawRoundedRect(pill, bh / 2.0, bh / 2.0);
        p.setPen(Qt::white);
        p.drawText(pill, Qt::AlignCenter, label);
    }

    p.end();
    return pm;
}

QString FileDrag::start(const QStringList &paths,
                        const QString &iconSource,
                        const QString &internalTag,
                        int iconSize,
                        int hotX,
                        int hotY,
                        qreal dpr)
{
    if (m_active || paths.isEmpty())
        return QStringLiteral("none");

    auto mime = buildMimeData(paths, internalTag);
    if (!mime)
        return QStringLiteral("none");

    qreal resolvedDpr = dpr;
    if (resolvedDpr <= 0.0) {
        if (QWindow *win = QGuiApplication::focusWindow())
            resolvedDpr = win->devicePixelRatio();
        else if (qGuiApp)
            resolvedDpr = qGuiApp->devicePixelRatio();
        else
            resolvedDpr = 1.0;
    }

    auto *drag = new QDrag(this);
    drag->setMimeData(mime.release());

    const QPixmap pm = renderDragPixmap(paths, iconSource, iconSize, resolvedDpr);
    drag->setPixmap(pm);
    const int logicalW = qRound(pm.width() / pm.devicePixelRatio());
    const int logicalH = qRound(pm.height() / pm.devicePixelRatio());
    const QPoint hotspot(hotX >= 0 ? hotX : logicalW / 2,
                         hotY >= 0 ? hotY : logicalH / 2);
    drag->setHotSpot(hotspot);

    m_active = true;
    emit activeChanged();

    const Qt::DropAction result = drag->exec(Qt::CopyAction | Qt::MoveAction, Qt::CopyAction);

    m_active = false;
    emit activeChanged();

    switch (result) {
    case Qt::CopyAction:
        return QStringLiteral("copy");
    case Qt::MoveAction:
    case Qt::TargetMoveAction:
        return QStringLiteral("move");
    default:
        return QStringLiteral("none");
    }
}
