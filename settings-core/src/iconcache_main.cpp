// Out-of-process themed-icon PNG renderer invoked by LerpFiles.IconCache.

#include "ThemeIconCache.h"

#include <QGuiApplication>
#include <QIcon>
#include <QList>
#include <QStringList>

#include <cstdio>
#include <utility>

namespace {

struct Job
{
    QString name;
    int px = 0;
};

int usage()
{
    std::fprintf(stderr, "usage: lerp-icon-cache --theme NAME --icon NAME --px N [--icon NAME --px N ...]\n");
    return 2;
}

} // namespace

int main(int argc, char **argv)
{
    // Render through Qt's offscreen plugin so no display connection is needed.
    if (qEnvironmentVariableIsEmpty("QT_QPA_PLATFORM"))
        qputenv("QT_QPA_PLATFORM", "offscreen");
    qputenv("QT_LOGGING_RULES", "qt.qpa.*=false");

    QGuiApplication app(argc, argv);
    app.setApplicationName(QStringLiteral("lerp-icon-cache"));

    QString theme;
    QList<Job> jobs;
    QString pendingIcon;
    int pendingPx = 0;

    const QStringList args = QCoreApplication::arguments();
    for (int i = 1; i < args.size(); ++i) {
        const QString &arg = args.at(i);
        if (arg == QLatin1String("--theme") && i + 1 < args.size()) {
            theme = args.at(++i);
        } else if (arg == QLatin1String("--icon") && i + 1 < args.size()) {
            if (!pendingIcon.isEmpty())
                jobs << Job{pendingIcon, pendingPx};
            pendingIcon = args.at(++i);
            pendingPx = 0;
        } else if (arg == QLatin1String("--px") && i + 1 < args.size()) {
            bool ok = false;
            pendingPx = args.at(++i).toInt(&ok);
            if (!ok || pendingPx <= 0)
                return usage();
        } else if (arg == QLatin1String("-h") || arg == QLatin1String("--help")) {
            usage();
            return 0;
        } else {
            return usage();
        }
    }
    if (!pendingIcon.isEmpty())
        jobs << Job{pendingIcon, pendingPx};
    if (theme.isEmpty() || jobs.isEmpty())
        return usage();

    QIcon::setThemeName(theme);
    QIcon::setFallbackThemeName(QStringLiteral("hicolor"));

    const ThemeIconCache::ThemeIndex index(theme);
    int rendered = 0;
    int failed = 0;
    for (const Job &job : std::as_const(jobs)) {
        if (job.name.isEmpty() || job.px <= 0) {
            ++failed;
            continue;
        }
        const QString png = ThemeIconCache::pngPath(theme, job.px, job.name);
        const QString meta = ThemeIconCache::metaPath(theme, job.px, job.name);
        QString error;
        if (ThemeIconCache::render(theme, job.name, job.px, png, meta, &error, &index)) {
            ++rendered;
            std::printf("icon %s %d %s\n", qPrintable(job.name), job.px, qPrintable(png));
        } else {
            ++failed;
            std::fprintf(stderr, "lerp-icon-cache: %s (%d px): %s\n", qPrintable(job.name), job.px, qPrintable(error));
        }
    }

    std::fflush(stdout);
    // Missing icons fall back to image://icon; only fail if nothing rendered.
    return rendered == 0 && failed > 0 ? 1 : 0;
}
