#pragma once

#include <QObject>
#include <QPixmap>
#include <QStringList>
#include <QtQml/qqmlregistration.h>
#include <memory>

class QMimeData;

// LerpFiles.FileDrag: initiates an OS-level Wayland/Qt QDrag for one or more
// local filesystem paths from a Quickshell surface (e.g. lerp-desktop).
class FileDrag : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON
    Q_PROPERTY(bool active READ active NOTIFY activeChanged)

public:
    static constexpr const char *InternalMimeType = "application/x-lerp-desktop-drag";

    explicit FileDrag(QObject *parent = nullptr);

    bool active() const { return m_active; }

    // Builds standard freedesktop file-drag MIME data (text/uri-list,
    // x-special/gnome-copied-files, text/plain, optional internal tag).
    static std::unique_ptr<QMimeData> buildMimeData(const QStringList &paths,
                                                    const QString &internalTag = QString());

    // Renders a HiDPI-aware translucent drag icon with stacked preview and
    // multi-item count pill badge when dragging >1 items.
    static QPixmap renderDragPixmap(const QStringList &paths,
                                    const QString &iconSource = QString(),
                                    int iconSize = 56,
                                    qreal dpr = 1.0);

    // Starts a blocking QDrag::exec() with Qt::CopyAction | Qt::MoveAction.
    // Returns "copy", "move", or "none". Never deletes source files on MoveAction.
    Q_INVOKABLE QString start(const QStringList &paths,
                              const QString &iconSource = QString(),
                              const QString &internalTag = QString(),
                              int iconSize = 56,
                              int hotX = -1,
                              int hotY = -1,
                              qreal dpr = 0.0);

signals:
    void activeChanged();

private:
    bool m_active = false;
};
