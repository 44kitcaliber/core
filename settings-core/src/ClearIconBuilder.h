#pragma once

#include <QImage>
#include <QString>

namespace ClearIconBuilder {

struct Options
{
    QString sourceDir;
    QString destDir;
    QString baseName = QStringLiteral("MacOS-Like");
    bool includeApps = true;
    int jobs = 0; // 0 = QThread::idealThreadCount()
};

struct Result
{
    bool ok = false;
    int rendered = 0;
    int failed = 0;
    int symlinks = 0;
    bool skippedLocked = false;
    QString error;
};

// One app icon file (SVG or bitmap, as from an absolute Icon= path) rendered the way the Clear themes
// render installed apps' hicolor icons: squircle-normalized, 192 px. Null when the file cannot be read.
QImage renderFile(const QString &path, bool dark);

// Full rebuild of <base>-Clear-Light and <base>-Clear-Dark into destDir.
Result buildAll(const Options &opts);

// Incremental sync: generate Clear icons only for newly installed .desktop apps.
Result syncInstalledApps(const Options &opts);

// Build Clear themes if missing; otherwise incrementally sync newly installed apps.
Result ensureThemes(const Options &opts);

} // namespace ClearIconBuilder
