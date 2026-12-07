#pragma once

#include <QColor>
#include <QImage>
#include <QString>

// WacOS's Tahoe app-icon styles, applied to a rendered icon (the "wacos" icon style source).
// Styled icons are cached under a pseudo theme "<base>@wacos-<style>-<d|l>[-rrggbb]".
namespace WacosIconStyle {

struct Spec
{
    QString base;   // the real icon theme the pixels come from
    QString style;  // "dark", "clear" or "tinted"
    bool dark = true;
    QColor accent;  // tinted only
};

// Pseudo theme name for a style, or the base theme itself for an unstyled request.
QString themeName(const QString &base, const QString &style, bool dark, const QColor &accent);
// True and fills spec when theme is a pseudo theme.
bool parse(const QString &theme, Spec *spec);
// The real theme behind a (possibly pseudo) theme name.
QString baseTheme(const QString &theme);
// Folders and the Trash keep their own look in every style, as in macOS 26 (WacOS pack_bitmap):
// they come from the base theme's light/dark variant; only the Trash is greyed in dark Clear.
bool keepsOwnStyle(const QString &name);
// Applies the style in place for icon name. image must be Format_ARGB32_Premultiplied.
void apply(QImage &image, const Spec &spec, const QString &name = QString());

} // namespace WacosIconStyle
