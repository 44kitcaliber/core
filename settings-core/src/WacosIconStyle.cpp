// WacOS's Tahoe app-icon styles (rust-teste/shell/src/ui.rs: style_icon, glass_icon), ported to
// premultiplied ARGB32, which has WacOS's BGRA byte order on little-endian.
//  - dark:   icons with a light background get a graphite background; the drawing keeps its colours.
//  - clear:  the icon becomes a piece of glass: a translucent white body, the drawing engraved in
//            white with a 2 px drop shadow, and a specular rim lit from the top left.
//  - tinted: the same glass, the body in the accent colour.
// The dark and light appearances differ for clear and tinted (graphite glass in dark mode).
// Folders, the Trash and documents are not restyled (dark Clear only greys the Trash, as WacOS does).
#include "WacosIconStyle.h"

#include <QRegularExpression>
#include <QStringList>
#include <QtMath>
#include <algorithm>
#include <cmath>
#include <vector>

namespace WacosIconStyle {
namespace {

const QLatin1String kTag("@wacos-");

inline unsigned char lr(float v)
{
    return static_cast<unsigned char>(std::lround(std::clamp(v, 0.0f, 1.0f) * 255.0f));
}

void glassIcon(int w, int h, unsigned char *px, bool tinted, float tr, float tg, float tb, bool dark)
{
    const int n = w * h;
    // 1) The icon's background colour: the average along a band about 14% in from the edge.
    double sr = 0, sg = 0, sb = 0;
    int cnt = 0;
    auto at = [&](int x, int y) {
        const unsigned char *q = px + (y * w + x) * 4;
        if (q[3] < 200)
            return;
        const double a = q[3] / 255.0;
        sb += q[0] / 255.0 / a;
        sg += q[1] / 255.0 / a;
        sr += q[2] / 255.0 / a;
        ++cnt;
    };
    const int m = std::max(2, w * 14 / 100);
    for (int k = m; k + m < w; ++k) {
        at(k, m);
        at(k, h - 1 - m);
    }
    for (int k = m; k + m < h; ++k) {
        at(m, k);
        at(w - 1 - m, k);
    }
    float bgR = 1, bgG = 1, bgB = 1;
    if (cnt > 0) {
        bgR = float(sr / cnt);
        bgG = float(sg / cnt);
        bgB = float(sb / cnt);
    }
    const float bgL = 0.2126f * bgR + 0.7152f * bgG + 0.0722f * bgB;

    // 2) Distance to the edge of the shape (chamfer, two passes).
    const float inf = 1e9f;
    std::vector<float> dist(n);
    for (int i = 0; i < n; ++i)
        dist[i] = px[i * 4 + 3] >= 128 ? inf : 0.0f;
    for (int y = 0; y < h; ++y) {
        for (int x = 0; x < w; ++x) {
            const int i = y * w + x;
            if (dist[i] == 0.0f)
                continue;
            float d = dist[i];
            if (x > 0)
                d = std::min(d, dist[i - 1] + 1.0f);
            if (y > 0)
                d = std::min(d, dist[i - w] + 1.0f);
            if (x > 0 && y > 0)
                d = std::min(d, dist[i - w - 1] + 1.4142f);
            if (x + 1 < w && y > 0)
                d = std::min(d, dist[i - w + 1] + 1.4142f);
            if (x == 0 || y == 0 || x + 1 == w)
                d = std::min(d, 1.0f);
            dist[i] = d;
        }
    }
    for (int y = h - 1; y >= 0; --y) {
        for (int x = w - 1; x >= 0; --x) {
            const int i = y * w + x;
            if (dist[i] == 0.0f)
                continue;
            float d = dist[i];
            if (x + 1 < w)
                d = std::min(d, dist[i + 1] + 1.0f);
            if (y + 1 < h)
                d = std::min(d, dist[i + w] + 1.0f);
            if (x + 1 < w && y + 1 < h)
                d = std::min(d, dist[i + w + 1] + 1.4142f);
            if (x > 0 && y + 1 < h)
                d = std::min(d, dist[i + w - 1] + 1.4142f);
            if (y + 1 == h || x == 0)
                d = std::min(d, 1.0f);
            dist[i] = d;
        }
    }

    const float s = w / 128.0f;
    const float cx = w / 2.0f, cy = h / 2.0f;
    const float bodyA = tinted ? (dark ? 0.30f : 0.36f) : (dark ? 0.10f : 0.16f);
    const float bR = tinted ? tr : 1.0f, bG = tinted ? tg : 1.0f, bB = tinted ? tb : 1.0f;

    // The drawing: how far each pixel is from the icon's background colour.
    std::vector<float> fm(n, 0.0f), lm(n, 0.0f);
    for (int i = 0; i < n; ++i) {
        const unsigned char *p = px + i * 4;
        const float a = p[3] / 255.0f;
        if (a <= 0.004f)
            continue;
        const float b = p[0] / 255.0f / a, g = p[1] / 255.0f / a, r = p[2] / 255.0f / a;
        lm[i] = 0.2126f * r + 0.7152f * g + 0.0722f * b;
        const float dc = std::sqrt((r - bgR) * (r - bgR) + (g - bgG) * (g - bgG) + (b - bgB) * (b - bgB));
        fm[i] = std::clamp((dc - 0.10f) / 0.30f, 0.0f, 1.0f);
        // Tinted: what is light in the original turns truly white (a dark background turns into the glass).
        if (tinted && bgL < 0.62f)
            fm[i] = std::max(fm[i], std::clamp((lm[i] - 0.62f) / 0.22f, 0.0f, 1.0f));
    }

    if (dark) {
        // Dark: a graphite glass piece with the drawing in light grey on a vertical gradient.
        for (int i = 0; i < n; ++i) {
            unsigned char *p = px + i * 4;
            const float a = p[3] / 255.0f;
            if (a <= 0.004f)
                continue;
            if (dist[i] == 0.0f) {
                const float k = a > 0.25f ? a * 0.35f : 0.0f; // anti-aliasing outside the shape: a faint grey edge
                const unsigned char v = lr(k * 0.8f);
                p[0] = v;
                p[1] = v;
                p[2] = v;
                p[3] = lr(k);
                continue;
            }
            const float x = float(i % w), y = float(i / w);
            const float yy = y / h, l = lm[i], f = fm[i], d = dist[i];
            float oR = 0.06f, oG = 0.06f, oB = 0.065f, oa = 0.24f;
            if (tinted) {
                oR = tr * 0.30f;
                oG = tg * 0.30f;
                oB = tb * 0.30f;
                oa = 0.62f;
            }
            const float top = 0.015f * std::clamp(1.0f - yy / 0.45f, 0.0f, 1.0f);
            oR += (1.0f - oR) * top;
            oG += (1.0f - oG) * top;
            oB += (1.0f - oB) * top;
            const float grad = 0.93f - 0.27f * yy;
            const float gv = std::clamp(grad * (0.58f + 0.48f * l), 0.30f, 0.97f);
            float gR = gv, gG = gv, gB = std::min(gv + 0.01f, 1.0f);
            if (tinted) {
                gR = gv * (0.62f + 0.38f * tr);
                gG = gv * (0.62f + 0.38f * tg);
                gB = gv * (0.62f + 0.38f * tb);
            }
            oR += (gR - oR) * f;
            oG += (gG - oG) * f;
            oB += (gB - oB) * f;
            oa += (0.96f - oa) * f;
            float nx = x + 0.5f - cx, ny = y + 0.5f - cy;
            const float nl = std::sqrt(nx * nx + ny * ny);
            if (nl > 0) {
                nx /= nl;
                ny /= nl;
            }
            const float key = std::max(-(nx + ny) * 0.70711f, 0.0f);
            float rim = d <= 1.2f * s ? 0.22f + 0.22f * key : 0.0f;
            rim += std::exp(-std::max(d - 1.0f, 0.0f) / (1.0f * s)) * 0.10f * key;
            rim = std::clamp(rim, 0.0f, 0.5f);
            oR += (0.85f - oR) * rim;
            oG += (0.85f - oG) * rim;
            oB += (0.87f - oB) * rim;
            oa += (1.0f - oa) * rim * 0.6f;
            oa = std::clamp(oa, 0.0f, 1.0f) * a;
            p[0] = lr(std::clamp(oB, 0.0f, 1.0f) * oa);
            p[1] = lr(std::clamp(oG, 0.0f, 1.0f) * oa);
            p[2] = lr(std::clamp(oR, 0.0f, 1.0f) * oa);
            p[3] = lr(oa);
        }
        return;
    }

    const int sh = std::max(1, int(std::lround(2.0f * s))); // the drawing's shadow, 2 px (at 128) down
    for (int i = 0; i < n; ++i) {
        const float a = px[i * 4 + 3] / 255.0f;
        if (a <= 0.004f)
            continue;
        if (dist[i] == 0.0f) {
            const float k = a > 0.25f ? a * 0.6f : 0.0f;
            const unsigned char v = lr(k);
            px[i * 4] = v;
            px[i * 4 + 1] = v;
            px[i * 4 + 2] = v;
            px[i * 4 + 3] = v;
            continue;
        }
        const float l = lm[i], f = fm[i];
        const int x = i % w, y = i / w;
        const float shadow = y >= sh ? fm[i - sh * w] * (1.0f - f) : 0.0f;
        const float d = dist[i];
        float nx = x + 0.5f - cx, ny = y + 0.5f - cy;
        const float nl = std::sqrt(nx * nx + ny * ny);
        if (nl > 0) {
            nx /= nl;
            ny /= nl;
        }
        const float key = std::max(-(nx + ny) * 0.70711f, 0.0f);
        const float fill = std::max((nx + ny) * 0.70711f, 0.0f) * 0.5f;
        const float edge = std::exp(-std::max(d - 1.0f, 0.0f) / (2.2f * s));
        const float rim = std::clamp((d <= 1.3f * s ? 0.70f : 0.0f) + edge * (0.30f + 0.70f * std::pow(key + fill, 1.5f)), 0.0f, 1.0f);
        const float yy = float(y) / h;
        const float top = 0.16f * std::clamp(1.0f - yy / 0.55f, 0.0f, 1.0f);
        float oa = bodyA + top;
        float oR = bR * (1.0f - 0.55f * shadow), oG = bG * (1.0f - 0.55f * shadow), oB = bB * (1.0f - 0.55f * shadow);
        oa += 0.16f * shadow;
        const float gv = std::clamp(0.92f + 0.16f * (l - 0.5f), 0.0f, 1.0f);
        const float ga = tinted ? 1.0f : 0.96f;
        oR += (gv - oR) * f;
        oG += (gv - oG) * f;
        oB += (gv - oB) * f;
        oa += (ga - oa) * f;
        oR += (1.0f - oR) * rim;
        oG += (1.0f - oG) * rim;
        oB += (1.0f - oB) * rim;
        oa += (1.0f - oa) * rim * 0.9f;
        oa = std::clamp(oa, 0.0f, 1.0f) * a;
        px[i * 4] = lr(std::clamp(oB, 0.0f, 1.0f) * oa);
        px[i * 4 + 1] = lr(std::clamp(oG, 0.0f, 1.0f) * oa);
        px[i * 4 + 2] = lr(std::clamp(oR, 0.0f, 1.0f) * oa);
        px[i * 4 + 3] = lr(oa);
    }
}

// Dark: only icons with a light background get it replaced (graphite), keeping saturated colours.
void darkIcon(int w, int h, unsigned char *px)
{
    double sum = 0;
    int n = 0;
    auto at = [&](int x, int y) {
        const unsigned char *q = px + (y * w + x) * 4;
        if (q[3] < 200)
            return;
        sum += (0.2126 * q[2] + 0.7152 * q[1] + 0.0722 * q[0]) / double(q[3]);
        ++n;
    };
    const int m = std::max(2, w * 12 / 100);
    for (int k = m; k + m < w; ++k) {
        at(k, m);
        at(k, h - 1 - m);
    }
    for (int k = m; k + m < h; ++k) {
        at(m, k);
        at(w - 1 - m, k);
    }
    if (!(n > 0 && sum / n > 0.6))
        return;
    for (int i = 0; i < w * h; ++i) {
        unsigned char *p = px + i * 4;
        const float a = p[3] / 255.0f;
        if (a <= 0.0f)
            continue;
        const float b = p[0] / 255.0f / a, g = p[1] / 255.0f / a, r = p[2] / 255.0f / a;
        const float l = 0.2126f * r + 0.7152f * g + 0.0722f * b;
        const float mx = std::max({r, g, b}), mn = std::min({r, g, b});
        const float sat = mx > 0 ? (mx - mn) / mx : 0.0f;
        const float bgk = std::clamp((l - 0.62f) / 0.3f, 0.0f, 1.0f) * std::clamp(1.0f - sat / 0.3f, 0.0f, 1.0f);
        const float dd = 0.13f + 0.10f * (1.0f - l);
        const float nr = r + (dd - r) * bgk, ng = g + (dd - g) * bgk, nb = b + (dd - b) * bgk;
        p[0] = lr(std::clamp(nb, 0.0f, 1.0f) * a);
        p[1] = lr(std::clamp(ng, 0.0f, 1.0f) * a);
        p[2] = lr(std::clamp(nr, 0.0f, 1.0f) * a);
        p[3] = lr(a);
    }
}

// WacOS's dark Clear Trash: grey levels at 92 % luminance, no glass.
void greyIcon(int w, int h, unsigned char *px)
{
    for (int i = 0; i < w * h; ++i) {
        unsigned char *p = px + i * 4;
        const float l = (0.2126f * p[2] + 0.7152f * p[1] + 0.0722f * p[0]) * 0.92f;
        const unsigned char v = static_cast<unsigned char>(std::min<float>(std::lround(std::min(l, 255.0f)), p[3]));
        p[0] = v;
        p[1] = v;
        p[2] = v;
    }
}

} // namespace

namespace {

bool isFolderOrTrash(const QString &n)
{
    return n.startsWith(QLatin1String("folder")) || n.startsWith(QLatin1String("user-trash"))
        || n.startsWith(QLatin1String("trash")) || n == QLatin1String("inode-directory")
        || n == QLatin1String("user-home") || n == QLatin1String("user-desktop");
}

// Freedesktop media-type icon names (shared-mime-info generic and specific icons).
bool isDocumentName(const QString &n)
{
    static const char *const prefixes[] = {"text-", "application-", "image-", "audio-", "video-", "font-",
                                           "model-", "multipart-", "package-", "x-office-", "inode-", "unknown"};
    for (const char *p : prefixes) {
        if (n.startsWith(QLatin1String(p)))
            return true;
    }
    return false;
}

} // namespace

bool isMimeTypeContext(const QString &path)
{
    if (path.isEmpty())
        return false;
    const QStringList parts = path.split(QLatin1Char('/'), Qt::SkipEmptyParts);
    // The last part is the file; theme context directories sit above it (<size>/mimetypes/x.svg
    // or mimetypes/<size>/x.svg).
    for (qsizetype i = 0; i + 1 < parts.size(); ++i) {
        if (parts[i].compare(QLatin1String("mimetypes"), Qt::CaseInsensitive) == 0
            || parts[i].compare(QLatin1String("mimes"), Qt::CaseInsensitive) == 0)
            return true;
    }
    return false;
}

bool keepsOwnStyle(const QString &name, const QString &sourcePath)
{
    const QString n = name.trimmed().toLower();
    if (isFolderOrTrash(n) || n.startsWith(QLatin1String("dock-open-in-finder")))
        return true;
    if (!sourcePath.isEmpty())
        return isMimeTypeContext(sourcePath);
    return isDocumentName(n);
}

QString themeName(const QString &base, const QString &style, bool dark, const QColor &accent)
{
    const QString st = style.trimmed().toLower();
    if (st != QLatin1String("dark") && st != QLatin1String("clear") && st != QLatin1String("tinted"))
        return base;
    QString name = base + kTag + st + (dark ? QStringLiteral("-d") : QStringLiteral("-l"));
    if (st == QLatin1String("tinted"))
        name += QLatin1Char('-') + (accent.isValid() ? accent : QColor(10, 132, 255)).name(QColor::HexRgb).mid(1);
    return name;
}

bool parse(const QString &theme, Spec *spec)
{
    static const QRegularExpression re(QStringLiteral("^(.+)@wacos-(dark|clear|tinted)-(d|l)(?:-([0-9a-fA-F]{6}))?$"));
    const QRegularExpressionMatch m = re.match(theme);
    if (!m.hasMatch())
        return false;
    if (spec) {
        spec->base = m.captured(1);
        spec->style = m.captured(2);
        spec->dark = m.captured(3) == QLatin1String("d");
        spec->accent = m.captured(4).isEmpty() ? QColor(10, 132, 255) : QColor(QLatin1Char('#') + m.captured(4));
    }
    return true;
}

QString baseTheme(const QString &theme)
{
    const int at = theme.indexOf(kTag);
    return at > 0 ? theme.left(at) : theme;
}

void apply(QImage &image, const Spec &spec, const QString &name, const QString &sourcePath)
{
    if (image.isNull())
        return;
    if (image.format() != QImage::Format_ARGB32_Premultiplied)
        image = image.convertToFormat(QImage::Format_ARGB32_Premultiplied);
    const int w = image.width(), h = image.height();
    if (image.bytesPerLine() != w * 4)
        return;
    unsigned char *px = image.bits();
    if (keepsOwnStyle(name, sourcePath)) {
        const QString n = name.trimmed().toLower();
        const bool trash = n.startsWith(QLatin1String("user-trash")) || n.startsWith(QLatin1String("trash"));
        if (trash && spec.style == QLatin1String("clear") && spec.dark)
            greyIcon(w, h, px);
        return;
    }
    if (spec.style == QLatin1String("dark")) {
        darkIcon(w, h, px);
    } else {
        const bool tinted = spec.style == QLatin1String("tinted");
        glassIcon(w, h, px, tinted, float(spec.accent.redF()), float(spec.accent.greenF()), float(spec.accent.blueF()), spec.dark);
    }
}

} // namespace WacosIconStyle
