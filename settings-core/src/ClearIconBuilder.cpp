#include "ClearIconBuilder.h"

#include "FileUtils.h"

#include <QBuffer>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QImage>
#include <QImageReader>
#include <QLockFile>
#include <QPainter>
#include <QProcess>
#include <QSaveFile>
#include <QSet>
#include <QStandardPaths>
#include <QThread>
#include <QThreadPool>
#include <QXmlStreamReader>
#include <QXmlStreamWriter>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <memory>
#include <queue>
#include <vector>

namespace {

constexpr int kIconSize = 192;
constexpr double kPi = 3.14159265358979323846;

struct Mask
{
    int w = 0;
    int h = 0;
    std::vector<uint8_t> data;

    Mask() = default;
    Mask(int width, int height, uint8_t fill = 0)
        : w(width)
        , h(height)
        , data(static_cast<size_t>(width) * static_cast<size_t>(height), fill)
    {
    }

    uint8_t &at(int x, int y) { return data[static_cast<size_t>(y) * w + x]; }
    uint8_t at(int x, int y) const { return data[static_cast<size_t>(y) * w + x]; }
};

struct GlassMaps
{
    Mask rimAng;
    Mask diagGloss;
    Mask botBounce;
};

const GlassMaps &glassMaps192()
{
    static const GlassMaps maps = [] {
        GlassMaps m;
        m.rimAng = Mask(kIconSize, kIconSize);
        m.diagGloss = Mask(kIconSize, kIconSize);
        m.botBounce = Mask(kIconSize, kIconSize);
        const double cx = (kIconSize - 1) * 0.5;
        const double cy = (kIconSize - 1) * 0.5;
        for (int y = 0; y < kIconSize; ++y) {
            const double ny = (y - cy) / std::max(1.0, cy);
            for (int x = 0; x < kIconSize; ++x) {
                const double nx = (x - cx) / std::max(1.0, cx);
                const double ang = std::atan2(ny, nx);
                const double tl = std::pow(std::max(0.0, std::cos(ang + 0.75 * kPi)), 2.4);
                const double br = std::pow(std::max(0.0, std::cos(ang - 0.25 * kPi)), 3.2);
                const double spec = std::min(1.0, 0.16 + 0.84 * tl + 0.62 * br);
                m.rimAng.at(x, y) = static_cast<uint8_t>(std::lround(255.0 * spec));

                const double td = std::clamp(1.0 - ((nx + 1.0) * 0.45 + (ny + 1.0) * 0.55), 0.0, 1.0);
                m.diagGloss.at(x, y) = static_cast<uint8_t>(std::lround(255.0 * std::pow(td, 1.7)));

                const double tb = std::clamp((((nx + 1.0) * 0.35 + (ny + 1.0) * 0.65) - 0.55) / 0.45, 0.0, 1.0);
                m.botBounce.at(x, y) = static_cast<uint8_t>(std::lround(255.0 * std::pow(tb, 1.8)));
            }
        }
        return m;
    }();
    return maps;
}

inline uint8_t clampU8(double v)
{
    if (v <= 0.0)
        return 0;
    if (v >= 255.0)
        return 255;
    return static_cast<uint8_t>(std::lround(v));
}

Mask extractAlpha(const QImage &img)
{
    Mask m(img.width(), img.height());
    for (int y = 0; y < img.height(); ++y) {
        const auto *row = reinterpret_cast<const QRgb *>(img.constScanLine(y));
        for (int x = 0; x < img.width(); ++x)
            m.at(x, y) = static_cast<uint8_t>(qAlpha(row[x]));
    }
    return m;
}

QRect maskBBox(const Mask &m, uint8_t minVal = 1)
{
    int x0 = m.w, y0 = m.h, x1 = -1, y1 = -1;
    for (int y = 0; y < m.h; ++y) {
        const uint8_t *row = m.data.data() + static_cast<size_t>(y) * m.w;
        for (int x = 0; x < m.w; ++x) {
            if (row[x] >= minVal) {
                if (x < x0) x0 = x;
                if (x > x1) x1 = x;
                if (y < y0) y0 = y;
                if (y > y1) y1 = y;
            }
        }
    }
    if (x1 < x0 || y1 < y0)
        return QRect();
    return QRect(x0, y0, x1 - x0 + 1, y1 - y0 + 1);
}

Mask scaleMask(const Mask &m, double factor)
{
    Mask out(m.w, m.h);
    for (size_t i = 0; i < m.data.size(); ++i)
        out.data[i] = clampU8(m.data[i] * factor);
    return out;
}

Mask multiplyMask(const Mask &a, const Mask &b)
{
    Mask out(a.w, a.h);
    for (size_t i = 0; i < a.data.size(); ++i)
        out.data[i] = static_cast<uint8_t>((static_cast<unsigned>(a.data[i]) * b.data[i] + 127U) / 255U);
    return out;
}

Mask subtractMask(const Mask &a, const Mask &b)
{
    Mask out(a.w, a.h);
    for (size_t i = 0; i < a.data.size(); ++i)
        out.data[i] = a.data[i] > b.data[i] ? static_cast<uint8_t>(a.data[i] - b.data[i]) : 0;
    return out;
}

Mask shiftMask(const Mask &m, int dx, int dy)
{
    Mask out(m.w, m.h, 0);
    for (int y = 0; y < m.h; ++y) {
        const int sy = y - dy;
        if (sy < 0 || sy >= m.h)
            continue;
        for (int x = 0; x < m.w; ++x) {
            const int sx = x - dx;
            if (sx >= 0 && sx < m.w)
                out.at(x, y) = m.at(sx, sy);
        }
    }
    return out;
}

Mask minFilterMask(const Mask &m, int radius)
{
    if (radius <= 0)
        return m;
    Mask tmp(m.w, m.h);
    for (int y = 0; y < m.h; ++y) {
        const uint8_t *row = m.data.data() + static_cast<size_t>(y) * m.w;
        uint8_t *dst = tmp.data.data() + static_cast<size_t>(y) * m.w;
        for (int x = 0; x < m.w; ++x) {
            uint8_t mv = 255;
            const int lo = std::max(0, x - radius);
            const int hi = std::min(m.w - 1, x + radius);
            for (int k = lo; k <= hi; ++k)
                mv = std::min(mv, row[k]);
            dst[x] = mv;
        }
    }
    Mask out(m.w, m.h);
    for (int y = 0; y < m.h; ++y) {
        const int lo = std::max(0, y - radius);
        const int hi = std::min(m.h - 1, y + radius);
        for (int x = 0; x < m.w; ++x) {
            uint8_t mv = 255;
            for (int k = lo; k <= hi; ++k)
                mv = std::min(mv, tmp.at(x, k));
            out.at(x, y) = mv;
        }
    }
    return out;
}

Mask gaussianBlurMask(const Mask &m, double sigma)
{
    if (sigma <= 0.15)
        return m;
    const int radius = std::max(1, static_cast<int>(std::ceil(sigma * 3.0)));
    std::vector<double> kernel(static_cast<size_t>(radius * 2 + 1));
    double sum = 0.0;
    const double inv2s2 = 1.0 / (2.0 * sigma * sigma);
    for (int i = -radius; i <= radius; ++i) {
        const double w = std::exp(-(i * i) * inv2s2);
        kernel[static_cast<size_t>(i + radius)] = w;
        sum += w;
    }
    for (double &w : kernel)
        w /= sum;

    std::vector<double> tmp(static_cast<size_t>(m.w) * m.h, 0.0);
    for (int y = 0; y < m.h; ++y) {
        const uint8_t *row = m.data.data() + static_cast<size_t>(y) * m.w;
        double *dst = tmp.data() + static_cast<size_t>(y) * m.w;
        for (int x = 0; x < m.w; ++x) {
            double acc = 0.0;
            for (int k = -radius; k <= radius; ++k) {
                const int sx = std::clamp(x + k, 0, m.w - 1);
                acc += row[sx] * kernel[static_cast<size_t>(k + radius)];
            }
            dst[x] = acc;
        }
    }

    Mask out(m.w, m.h);
    for (int y = 0; y < m.h; ++y) {
        for (int x = 0; x < m.w; ++x) {
            double acc = 0.0;
            for (int k = -radius; k <= radius; ++k) {
                const int sy = std::clamp(y + k, 0, m.h - 1);
                acc += tmp[static_cast<size_t>(sy) * m.w + x] * kernel[static_cast<size_t>(k + radius)];
            }
            out.at(x, y) = clampU8(acc);
        }
    }
    return out;
}

Mask erodeSoftMask(const Mask &m, double radius)
{
    if (radius <= 0.0)
        return m;
    Mask b = gaussianBlurMask(m, radius);
    for (uint8_t &v : b.data) {
        const int scaled = (static_cast<int>(v) - 200) * 5;
        v = static_cast<uint8_t>(std::clamp(scaled, 0, 255));
    }
    return b;
}

Mask crispInnerRing(const Mask &shape, int pxWidth)
{
    return multiplyMask(subtractMask(shape, minFilterMask(shape, std::max(1, pxWidth))), shape);
}

Mask verticalGradMask(int w, int h, double top, double bottom)
{
    Mask out(w, h);
    const double denom = std::max(1.0, static_cast<double>(h - 1));
    for (int y = 0; y < h; ++y) {
        const double t = y / denom;
        const uint8_t v = clampU8(255.0 * (top + (bottom - top) * t));
        std::fill_n(out.data.data() + static_cast<size_t>(y) * w, w, v);
    }
    return out;
}

Mask glyphBBoxVGrad(const Mask &gmask, double topA, double botA)
{
    const QRect bb = maskBBox(gmask);
    if (!bb.isValid())
        return scaleMask(gmask, topA);
    const double y0 = bb.top();
    const double span = std::max(1.0, static_cast<double>(bb.height() - 1));
    Mask out(gmask.w, gmask.h);
    for (int y = 0; y < gmask.h; ++y) {
        const double t = std::clamp((y - y0) / span, 0.0, 1.0);
        const double f = topA + (botA - topA) * std::pow(t, 1.25);
        const uint8_t *src = gmask.data.data() + static_cast<size_t>(y) * gmask.w;
        uint8_t *dst = out.data.data() + static_cast<size_t>(y) * gmask.w;
        for (int x = 0; x < gmask.w; ++x)
            dst[x] = clampU8(src[x] * f);
    }
    return out;
}

struct RgbaCanvas
{
    int w = 0;
    int h = 0;
    // Straight (non-premultiplied) float RGBA in [0..1] for accurate compositing.
    std::vector<float> r;
    std::vector<float> g;
    std::vector<float> b;
    std::vector<float> a;

    RgbaCanvas(int width, int height)
        : w(width)
        , h(height)
        , r(static_cast<size_t>(width) * height, 0.0f)
        , g(static_cast<size_t>(width) * height, 0.0f)
        , b(static_cast<size_t>(width) * height, 0.0f)
        , a(static_cast<size_t>(width) * height, 0.0f)
    {
    }

    void compositeSolid(uint8_t sr, uint8_t sg, uint8_t sb, const Mask &alpha)
    {
        const float fr = sr / 255.0f;
        const float fg = sg / 255.0f;
        const float fb = sb / 255.0f;
        const size_t n = alpha.data.size();
        for (size_t i = 0; i < n; ++i) {
            const float sa = alpha.data[i] / 255.0f;
            if (sa <= 0.0f)
                continue;
            const float da = a[i];
            const float invSa = 1.0f - sa;
            const float oa = sa + da * invSa;
            if (oa > 1e-6f) {
                r[i] = (fr * sa + r[i] * da * invSa) / oa;
                g[i] = (fg * sa + g[i] * da * invSa) / oa;
                b[i] = (fb * sa + b[i] * da * invSa) / oa;
                a[i] = oa;
            }
        }
    }

    QImage toQImage(const Mask &clipAlpha) const
    {
        QImage img(w, h, QImage::Format_ARGB32);
        for (int y = 0; y < h; ++y) {
            auto *row = reinterpret_cast<QRgb *>(img.scanLine(y));
            const size_t base = static_cast<size_t>(y) * w;
            for (int x = 0; x < w; ++x) {
                const size_t i = base + x;
                const uint8_t oa = std::min(clampU8(a[i] * 255.0), clipAlpha.data[i]);
                if (oa == 0) {
                    row[x] = qRgba(0, 0, 0, 0);
                } else {
                    row[x] = qRgba(clampU8(r[i] * 255.0), clampU8(g[i] * 255.0), clampU8(b[i] * 255.0), oa);
                }
            }
        }
        return img;
    }
};

QImage rasterSvg(const QByteArray &svgData, int size)
{
    QBuffer buf;
    buf.setData(svgData);
    buf.open(QIODevice::ReadOnly);
    QImageReader reader(&buf, "svg");
    QSize origSize = reader.size();
    if (origSize.isValid() && origSize.width() > 0 && origSize.height() > 0) {
        origSize.scale(size, size, Qt::KeepAspectRatio);
        reader.setScaledSize(origSize);
    } else {
        reader.setScaledSize(QSize(size, size));
    }
    QImage img = reader.read();
    if (img.isNull())
        return QImage();
    if (img.format() != QImage::Format_ARGB32)
        img = img.convertToFormat(QImage::Format_ARGB32);
    QImage canvas(size, size, QImage::Format_ARGB32);
    canvas.fill(Qt::transparent);
    QPainter p(&canvas);
    p.setRenderHint(QPainter::SmoothPixmapTransform, true);
    p.drawImage((size - img.width()) / 2, (size - img.height()) / 2, img);
    return canvas;
}

struct SvgNode
{
    QString name;
    QXmlStreamAttributes attrs;
    QXmlStreamNamespaceDeclarations nsDecls;
    QString text;
    std::vector<std::unique_ptr<SvgNode>> children;
    int drawableId = -1;
};

bool isContainerSkipTag(const QString &tag)
{
    return tag == QLatin1String("defs") || tag == QLatin1String("clipPath") || tag == QLatin1String("mask") ||
           tag == QLatin1String("pattern") || tag == QLatin1String("metadata") ||
           tag == QLatin1String("linearGradient") || tag == QLatin1String("radialGradient");
}

bool isDrawableTag(const QString &tag)
{
    return tag == QLatin1String("path") || tag == QLatin1String("rect") || tag == QLatin1String("circle") ||
           tag == QLatin1String("ellipse") || tag == QLatin1String("polygon") || tag == QLatin1String("polyline") ||
           tag == QLatin1String("image") || tag == QLatin1String("text") || tag == QLatin1String("use");
}

std::unique_ptr<SvgNode> parseSvgTree(const QByteArray &data, std::vector<SvgNode *> &drawables)
{
    QXmlStreamReader xr(data);
    std::vector<SvgNode *> stack;
    std::unique_ptr<SvgNode> root;
    int skipDepth = 0;

    while (!xr.atEnd()) {
        const auto token = xr.readNext();
        if (token == QXmlStreamReader::StartElement) {
            auto node = std::make_unique<SvgNode>();
            node->name = xr.qualifiedName().toString();
            node->attrs = xr.attributes();
            node->nsDecls = xr.namespaceDeclarations();
            const QString local = xr.name().toString();

            if (skipDepth == 0) {
                if (isContainerSkipTag(local)) {
                    ++skipDepth;
                } else if (isDrawableTag(local)) {
                    node->drawableId = static_cast<int>(drawables.size());
                    drawables.push_back(node.get());
                }
            } else {
                ++skipDepth;
            }

            SvgNode *raw = node.get();
            if (stack.empty()) {
                root = std::move(node);
            } else {
                stack.back()->children.push_back(std::move(node));
            }
            stack.push_back(raw);
        } else if (token == QXmlStreamReader::Characters && !stack.empty()) {
            if (!xr.isWhitespace())
                stack.back()->text += xr.text().toString();
        } else if (token == QXmlStreamReader::EndElement && !stack.empty()) {
            if (skipDepth > 0)
                --skipDepth;
            stack.pop_back();
        }
    }
    if (xr.hasError())
        return nullptr;
    return root;
}

void writeSvgNode(QXmlStreamWriter &xw, const SvgNode &node, const std::vector<bool> &hidden)
{
    if (node.drawableId >= 0 && node.drawableId < static_cast<int>(hidden.size()) && hidden[node.drawableId])
        return;

    xw.writeStartElement(node.name);
    for (const auto &ns : node.nsDecls) {
        if (ns.prefix().isEmpty())
            xw.writeDefaultNamespace(ns.namespaceUri().toString());
        else
            xw.writeNamespace(ns.namespaceUri().toString(), ns.prefix().toString());
    }
    for (const auto &attr : node.attrs)
        xw.writeAttribute(attr.qualifiedName().toString(), attr.value().toString());
    if (!node.text.isEmpty())
        xw.writeCharacters(node.text);
    for (const auto &ch : node.children)
        writeSvgNode(xw, *ch, hidden);
    xw.writeEndElement();
}

QByteArray serializeSvg(const SvgNode &root, const std::vector<bool> &hidden)
{
    QByteArray out;
    out.reserve(4096);
    QXmlStreamWriter xw(&out);
    writeSvgNode(xw, root, hidden);
    return out;
}

struct SplitResult
{
    QImage original;
    Mask shape;
    QImage artwork;
    bool layered = false;
};

inline int rgbDist(QRgb a, QRgb b)
{
    return std::max({std::abs(qRed(a) - qRed(b)), std::abs(qGreen(a) - qGreen(b)), std::abs(qBlue(a) - qBlue(b))});
}

QImage normalizeSquircleSize(const QImage &im, int targetSpan = 160)
{
    const Mask alpha = extractAlpha(im);
    const QRect bb = maskBBox(alpha);
    if (!bb.isValid())
        return im;
    const int span = std::max(bb.width(), bb.height());
    if (span <= targetSpan + 3)
        return im;
    const double scale = static_cast<double>(targetSpan) / span;
    const int nw = std::max(1, static_cast<int>(std::lround(bb.width() * scale)));
    const int nh = std::max(1, static_cast<int>(std::lround(bb.height() * scale)));
    const QImage resized = im.copy(bb).scaled(nw, nh, Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
    QImage canvas(im.size(), QImage::Format_ARGB32);
    canvas.fill(Qt::transparent);
    QPainter p(&canvas);
    p.drawImage((im.width() - nw) / 2, (im.height() - nh) / 2, resized);
    return canvas;
}

void normalizeSplitTriple(SplitResult &sr, int targetSpan = 160)
{
    const QRect bb = maskBBox(sr.shape);
    if (!bb.isValid())
        return;
    const int span = std::max(bb.width(), bb.height());
    if (span <= targetSpan + 3)
        return;
    const double scale = static_cast<double>(targetSpan) / span;
    const int nw = std::max(1, static_cast<int>(std::lround(bb.width() * scale)));
    const int nh = std::max(1, static_cast<int>(std::lround(bb.height() * scale)));
    const int w = sr.original.width();
    const int h = sr.original.height();
    const int ox = (w - nw) / 2;
    const int oy = (h - nh) / 2;

    auto fitImg = [&](const QImage &im) {
        QImage out(w, h, QImage::Format_ARGB32);
        out.fill(Qt::transparent);
        QPainter p(&out);
        p.drawImage(ox, oy, im.copy(bb).scaled(nw, nh, Qt::IgnoreAspectRatio, Qt::SmoothTransformation));
        return out;
    };

    QImage shapeImg(w, h, QImage::Format_ARGB32);
    for (int y = 0; y < h; ++y) {
        auto *row = reinterpret_cast<QRgb *>(shapeImg.scanLine(y));
        for (int x = 0; x < w; ++x) {
            const uint8_t a = sr.shape.at(x, y);
            row[x] = qRgba(255, 255, 255, a);
        }
    }
    sr.original = fitImg(sr.original);
    sr.artwork = fitImg(sr.artwork);
    sr.shape = extractAlpha(fitImg(shapeImg));
}

SplitResult splitFlatPng(const QImage &original)
{
    SplitResult res;
    res.original = original;
    res.shape = extractAlpha(original);
    res.artwork = original;
    res.layered = false;

    const int w = original.width();
    const int h = original.height();
    const QRect bb = maskBBox(res.shape);
    if (!bb.isValid() || bb.width() < w * 0.45 || bb.height() < h * 0.45)
        return res;

    int opaqueInBBox = 0;
    for (int y = bb.top(); y <= bb.bottom(); ++y) {
        for (int x = bb.left(); x <= bb.right(); ++x) {
            if (res.shape.at(x, y) >= 200)
                ++opaqueInBBox;
        }
    }
    const double fillRatio = static_cast<double>(opaqueInBBox) / std::max(1, bb.width() * bb.height());
    if (fillRatio < 0.72)
        return res;

    const Mask innerOpaque = minFilterMask(res.shape, 3);
    const Mask innerMore = minFilterMask(res.shape, 6);
    const Mask ringMask = subtractMask(innerOpaque, innerMore);

    auto pxAt = [&](int x, int y) -> QRgb {
        return reinterpret_cast<const QRgb *>(original.constScanLine(y))[x];
    };

    std::vector<uint8_t> plate(static_cast<size_t>(w) * h, 0);
    std::queue<int> q;
    int seedCount = 0;

    for (int y = 0; y < h; ++y) {
        for (int x = 0; x < w; ++x) {
            if (ringMask.at(x, y) <= 180)
                continue;
            const QRgb c = pxAt(x, y);
            if (qAlpha(c) <= 220)
                continue;
            int maxDiff = -1;
            const int dirs[4][2] = {{-1, 0}, {1, 0}, {0, -1}, {0, 1}};
            for (const auto &d : dirs) {
                const int nx = x + d[0], ny = y + d[1];
                if (nx >= 0 && nx < w && ny >= 0 && ny < h && innerOpaque.at(nx, ny) > 180)
                    maxDiff = std::max(maxDiff, rgbDist(c, pxAt(nx, ny)));
            }
            if (maxDiff >= 0 && maxDiff <= 16) {
                const int idx = y * w + x;
                plate[idx] = 1;
                q.push(idx);
                ++seedCount;
            }
        }
    }

    if (seedCount < 40)
        return res;

    while (!q.empty()) {
        const int idx = q.front();
        q.pop();
        const int x = idx % w;
        const int y = idx / w;
        const QRgb c = pxAt(x, y);
        const int dirs[4][2] = {{-1, 0}, {1, 0}, {0, -1}, {0, 1}};
        for (const auto &d : dirs) {
            const int nx = x + d[0], ny = y + d[1];
            if (nx < 0 || nx >= w || ny < 0 || ny >= h)
                continue;
            const int nidx = ny * w + nx;
            if (plate[nidx])
                continue;
            const QRgb p = pxAt(nx, ny);
            if (qAlpha(p) < 160)
                continue;
            if (rgbDist(c, p) <= 8) {
                plate[nidx] = 1;
                q.push(nidx);
            }
        }
    }

    std::vector<QRgb> plateRgbs;
    plateRgbs.reserve(static_cast<size_t>(w) * h / 4);
    for (int y = 0; y < h; ++y) {
        for (int x = 0; x < w; ++x) {
            if (plate[static_cast<size_t>(y) * w + x])
                plateRgbs.push_back(pxAt(x, y));
        }
    }

    bool hasUniformMed = false;
    QRgb uniformMed = 0;
    if (plateRgbs.size() > 100) {
        std::vector<int> rs, gs, bs;
        rs.reserve(plateRgbs.size() / 4 + 1);
        gs.reserve(plateRgbs.size() / 4 + 1);
        bs.reserve(plateRgbs.size() / 4 + 1);
        for (size_t i = 0; i < plateRgbs.size(); i += 4) {
            rs.push_back(qRed(plateRgbs[i]));
            gs.push_back(qGreen(plateRgbs[i]));
            bs.push_back(qBlue(plateRgbs[i]));
        }
        auto median = [](std::vector<int> &v) {
            std::nth_element(v.begin(), v.begin() + v.size() / 2, v.end());
            return v[v.size() / 2];
        };
        const QRgb med = qRgb(median(rs), median(gs), median(bs));
        int agree = 0;
        for (size_t i = 0; i < plateRgbs.size(); i += 4) {
            if (rgbDist(plateRgbs[i], med) <= 26)
                ++agree;
        }
        const double frac = static_cast<double>(agree) / std::max<size_t>(1, rs.size());
        if (frac >= 0.78) {
            hasUniformMed = true;
            uniformMed = med;
            for (int y = 0; y < h; ++y) {
                for (int x = 0; x < w; ++x) {
                    const size_t idx = static_cast<size_t>(y) * w + x;
                    if (!plate[idx]) {
                        const QRgb p = pxAt(x, y);
                        if (qAlpha(p) > 160 && rgbDist(p, med) <= 28)
                            plate[idx] = 1;
                    }
                }
            }
        } else {
            for (int y = 0; y < h; ++y) {
                std::vector<int> rrow, grow, brow;
                std::vector<QRgb> rowP;
                for (int x = 0; x < w; ++x) {
                    if (plate[static_cast<size_t>(y) * w + x]) {
                        const QRgb p = pxAt(x, y);
                        rowP.push_back(p);
                        rrow.push_back(qRed(p));
                        grow.push_back(qGreen(p));
                        brow.push_back(qBlue(p));
                    }
                }
                if (rowP.size() >= 12) {
                    const QRgb rmed = qRgb(median(rrow), median(grow), median(brow));
                    int ragree = 0;
                    for (QRgb p : rowP) {
                        if (rgbDist(p, rmed) <= 22)
                            ++ragree;
                    }
                    if (static_cast<double>(ragree) / rowP.size() >= 0.80) {
                        for (int x = 0; x < w; ++x) {
                            const size_t idx = static_cast<size_t>(y) * w + x;
                            if (!plate[idx]) {
                                const QRgb p = pxAt(x, y);
                                if (qAlpha(p) > 160 && rgbDist(p, rmed) <= 22)
                                    plate[idx] = 1;
                            }
                        }
                    }
                }
            }
        }
    }

    int opaqueCnt = 0;
    int plateCnt = 0;
    Mask artAlpha(w, h, 0);
    for (int y = 0; y < h; ++y) {
        for (int x = 0; x < w; ++x) {
            const uint8_t sa = res.shape.at(x, y);
            if (sa > 180)
                ++opaqueCnt;
            const bool isPlate = plate[static_cast<size_t>(y) * w + x] || (sa > 0 && innerOpaque.at(x, y) == 0);
            if (isPlate) {
                if (sa > 180)
                    ++plateCnt;
                continue;
            }
            if (sa > 0) {
                if (hasUniformMed) {
                    const int d = rgbDist(pxAt(x, y), uniformMed);
                    const int soft = std::clamp(static_cast<int>(std::lround(255.0 * (d - 16) / 48.0)), 0, 255);
                    artAlpha.at(x, y) = static_cast<uint8_t>((static_cast<unsigned>(sa) * soft) / 255U);
                } else {
                    artAlpha.at(x, y) = sa;
                }
            }
        }
    }

    const double ratio = static_cast<double>(plateCnt) / std::max(1, opaqueCnt);
    if (ratio < 0.22 || ratio > 0.96)
        return res;

    artAlpha = multiplyMask(artAlpha, erodeSoftMask(res.shape, std::max(1.0, w * 0.025)));
    if (!maskBBox(artAlpha).isValid())
        return res;

    QImage artwork = original.copy();
    for (int y = 0; y < h; ++y) {
        auto *row = reinterpret_cast<QRgb *>(artwork.scanLine(y));
        for (int x = 0; x < w; ++x)
            row[x] = qRgba(qRed(row[x]), qGreen(row[x]), qBlue(row[x]), artAlpha.at(x, y));
    }
    res.artwork = artwork;
    res.layered = true;
    return res;
}

SplitResult splitSvgLayers(const QString &svgPath, int size)
{
    SplitResult res;
    QFile f(svgPath);
    if (!f.open(QIODevice::ReadOnly))
        return res;
    const QByteArray data = f.readAll();
    const QImage original = rasterSvg(data, size);
    if (original.isNull())
        return res;

    std::vector<SvgNode *> drawables;
    std::unique_ptr<SvgNode> root = parseSvgTree(data, drawables);
    if (!root || drawables.empty())
        return splitFlatPng(original);

    const int count = static_cast<int>(drawables.size());
    const int probeLimit = std::min(count, 24);
    std::vector<bool> removed(static_cast<size_t>(count), false);
    int plateIdx = -1;
    bool foundArt = false;

    for (int i = 0; i < probeLimit; ++i) {
        const QString cid = drawables[i]->attrs.value(QStringLiteral("id")).toString();
        if (cid == QLatin1String("tahoeShadow") || cid == QLatin1String("tahoeOutline")) {
            removed[i] = true;
            continue;
        }

        std::vector<bool> onlyOne(static_cast<size_t>(count), true);
        onlyOne[i] = false;
        const QImage iso = rasterSvg(serializeSvg(*root, onlyOne), 64);
        if (iso.isNull())
            return splitFlatPng(original);

        const Mask a = extractAlpha(iso);
        int centerSolid = 0;
        for (int y = 12; y < 52; ++y) {
            for (int x = 12; x < 52; ++x) {
                if (a.at(x, y) >= 231)
                    ++centerSolid;
            }
        }
        int totalSolid = 0;
        for (uint8_t v : a.data) {
            if (v >= 231)
                ++totalSolid;
        }
        const double solid = centerSolid / 1600.0;
        const double area = totalSolid / 4096.0;

        if (!foundArt && solid > 0.85 && area > 0.48) {
            if (plateIdx < 0)
                plateIdx = i;
            for (int k = 0; k <= i; ++k)
                removed[k] = true;
        } else if (plateIdx >= 0) {
            uint8_t centralMax = 0;
            for (int y = 18; y < 46; ++y) {
                for (int x = 18; x < 46; ++x)
                    centralMax = std::max(centralMax, a.at(x, y));
            }
            const QRect bb = maskBBox(a);
            const bool wide = bb.isValid() && bb.left() < 9 && bb.top() < 9 && bb.right() > 54 && bb.bottom() > 54;
            const QString tag = drawables[i]->name.section(QLatin1Char(':'), -1);
            if (centralMax < 8 && wide) {
                removed[i] = true;
            } else if (tag == QLatin1String("image") && !foundArt) {
                removed[i] = true;
            } else {
                foundArt = true;
            }
        }
    }

    if (plateIdx < 0)
        return splitFlatPng(original);

    const QImage artwork = rasterSvg(serializeSvg(*root, removed), size);
    std::vector<bool> onlyPlate(static_cast<size_t>(count), true);
    onlyPlate[plateIdx] = false;
    const QImage plateImg = rasterSvg(serializeSvg(*root, onlyPlate), size);
    if (artwork.isNull() || plateImg.isNull())
        return splitFlatPng(original);

    const Mask artAlpha = extractAlpha(artwork);
    if (!maskBBox(artAlpha).isValid())
        return splitFlatPng(original);

    res.original = original;
    res.shape = extractAlpha(plateImg);
    res.artwork = artwork;
    res.layered = true;
    return res;
}

Mask buildGlyphLuminanceMask(const QImage &artwork, const Mask &shape)
{
    const int w = artwork.width();
    const int h = artwork.height();
    const Mask ga = extractAlpha(artwork);
    std::vector<uint8_t> lum(static_cast<size_t>(w) * h);
    int hist[256] = {};
    int total = 0;

    for (int y = 0; y < h; ++y) {
        const auto *row = reinterpret_cast<const QRgb *>(artwork.constScanLine(y));
        const size_t base = static_cast<size_t>(y) * w;
        for (int x = 0; x < w; ++x) {
            const QRgb c = row[x];
            const uint8_t l = clampU8(0.2126 * qRed(c) + 0.7152 * qGreen(c) + 0.0722 * qBlue(c));
            lum[base + x] = l;
            if (ga.data[base + x] > 120) {
                ++hist[l];
                ++total;
            }
        }
    }
    if (total == 0)
        total = 1;

    int acc = 0, lo = 0, hi = 255;
    for (int v = 0; v < 256; ++v) {
        const int prev = acc;
        acc += hist[v];
        if (prev < total * 0.05 && acc >= total * 0.05)
            lo = v;
        if (prev < total * 0.95 && acc >= total * 0.95)
            hi = v;
    }

    const int spread = hi - lo;
    Mask mask(w, h);
    if (spread > 55) {
        for (size_t i = 0; i < lum.size(); ++i) {
            const double norm = std::clamp(static_cast<double>(lum[i] - lo) / spread, 0.0, 1.0);
            const unsigned shaded = static_cast<unsigned>(std::lround(165.0 + 90.0 * norm));
            mask.data[i] = static_cast<uint8_t>((static_cast<unsigned>(ga.data[i]) * shaded + 127U) / 255U);
        }
    } else {
        mask = ga;
    }
    return multiplyMask(mask, shape);
}

QImage renderClear(const SplitResult &sr, bool isDark)
{
    const int w = sr.original.width();
    const int h = sr.original.height();
    const GlassMaps &maps = glassMaps192();

    const Mask sharpRim = crispInnerRing(sr.shape, 2);
    const Mask fineRim = crispInnerRing(sr.shape, 1);
    const Mask lgRim = multiplyMask(sharpRim, maps.rimAng);
    const Mask lgFine = multiplyMask(fineRim, maps.rimAng);
    const Mask rimBloom = multiplyMask(gaussianBlurMask(lgRim, 1.8), sr.shape);

    RgbaCanvas out(w, h);

    if (!sr.layered) {
        Mask lumShaded(w, h);
        for (int y = 0; y < h; ++y) {
            const auto *row = reinterpret_cast<const QRgb *>(sr.original.constScanLine(y));
            const size_t base = static_cast<size_t>(y) * w;
            for (int x = 0; x < w; ++x) {
                const QRgb c = row[x];
                const double l = (0.2126 * qRed(c) + 0.7152 * qGreen(c) + 0.0722 * qBlue(c)) / 255.0;
                lumShaded.data[base + x] = clampU8((isDark ? 120.0 : 130.0) + (isDark ? 135.0 : 125.0) * l);
            }
        }
        const Mask vSheen = verticalGradMask(w, h, 0.92, 0.44);
        const Mask reflM = multiplyMask(multiplyMask(sr.shape, vSheen), lumShaded);
        if (isDark) {
            out.compositeSolid(8, 12, 20, scaleMask(sr.shape, 0.52));
            out.compositeSolid(245, 250, 255, scaleMask(reflM, 0.65));
            out.compositeSolid(255, 255, 255, scaleMask(lgRim, 0.42));
        } else {
            out.compositeSolid(248, 252, 255, multiplyMask(scaleMask(sr.shape, 0.24), verticalGradMask(w, h, 1.0, 0.30)));
            out.compositeSolid(255, 255, 255, scaleMask(reflM, 0.62));
            out.compositeSolid(255, 255, 255, scaleMask(lgRim, 0.52));
        }
        return out.toQImage(sr.shape);
    }

    const Mask gmask = buildGlyphLuminanceMask(sr.artwork, sr.shape);

    if (isDark) {
        out.compositeSolid(4, 8, 14, multiplyMask(scaleMask(sr.shape, 0.66), verticalGradMask(w, h, 0.48, 1.0)));
        out.compositeSolid(220, 235, 255, scaleMask(multiplyMask(sr.shape, maps.diagGloss), 0.09));
        out.compositeSolid(195, 220, 255, scaleMask(multiplyMask(sr.shape, maps.botBounce), 0.06));

        const Mask sh = multiplyMask(scaleMask(gaussianBlurMask(shiftMask(gmask, 0, static_cast<int>(std::lround(w * 0.015))), w * 0.018), 0.48), sr.shape);
        out.compositeSolid(0, 2, 6, sh);

        out.compositeSolid(250, 253, 255, glyphBBoxVGrad(gmask, 0.94, 0.44));
        out.compositeSolid(255, 255, 255, scaleMask(multiplyMask(crispInnerRing(gmask, 1), maps.rimAng), 0.35));

        out.compositeSolid(235, 245, 255, scaleMask(rimBloom, 0.16));
        out.compositeSolid(255, 255, 255, scaleMask(lgRim, 0.46));
        out.compositeSolid(255, 255, 255, scaleMask(lgFine, 0.28));
    } else {
        out.compositeSolid(248, 252, 255, multiplyMask(scaleMask(sr.shape, 0.21), verticalGradMask(w, h, 1.0, 0.18)));
        out.compositeSolid(255, 255, 255, scaleMask(multiplyMask(sr.shape, maps.diagGloss), 0.10));
        out.compositeSolid(240, 248, 255, scaleMask(multiplyMask(sr.shape, maps.botBounce), 0.06));

        const Mask sh = multiplyMask(scaleMask(gaussianBlurMask(shiftMask(gmask, 0, static_cast<int>(std::lround(w * 0.015))), w * 0.022), 0.22), sr.shape);
        out.compositeSolid(10, 22, 42, sh);

        out.compositeSolid(255, 255, 255, glyphBBoxVGrad(gmask, 0.95, 0.45));
        out.compositeSolid(255, 255, 255, scaleMask(multiplyMask(crispInnerRing(gmask, 1), maps.rimAng), 0.30));

        out.compositeSolid(255, 255, 255, scaleMask(rimBloom, 0.18));
        out.compositeSolid(255, 255, 255, scaleMask(lgRim, 0.50));
        out.compositeSolid(255, 255, 255, scaleMask(lgFine, 0.30));
    }

    return out.toQImage(sr.shape);
}

struct IconTask
{
    QString srcPath;
    QString outLight;
    QString outDark;
    bool isSvg = false;
    bool normalize = false;
};

struct SymlinkSpec
{
    QString linkName;
    QString targetName;
};

SplitResult splitTask(const IconTask &task)
{
    SplitResult sr;
    if (task.isSvg) {
        sr = splitSvgLayers(task.srcPath, kIconSize);
        if (sr.original.isNull())
            return sr;
        if (task.normalize)
            normalizeSplitTriple(sr);
    } else {
        QImage raw(task.srcPath);
        if (raw.isNull())
            return sr;
        if (raw.format() != QImage::Format_ARGB32)
            raw = raw.convertToFormat(QImage::Format_ARGB32);
        if (raw.width() > kIconSize || raw.height() > kIconSize)
            raw = raw.scaled(kIconSize, kIconSize, Qt::KeepAspectRatio, Qt::SmoothTransformation);
        QImage orig(kIconSize, kIconSize, QImage::Format_ARGB32);
        orig.fill(Qt::transparent);
        {
            QPainter p(&orig);
            p.drawImage((kIconSize - raw.width()) / 2, (kIconSize - raw.height()) / 2, raw);
        }
        if (task.normalize)
            orig = normalizeSquircleSize(orig);
        sr = splitFlatPng(orig);
    }
    return sr;
}

bool processOne(const IconTask &task)
{
    const SplitResult sr = splitTask(task);
    if (sr.original.isNull())
        return false;
    const QImage lightImg = renderClear(sr, false);
    const QImage darkImg = renderClear(sr, true);
    return lightImg.save(task.outLight, "PNG") && darkImg.save(task.outDark, "PNG");
}

QString findBaseTheme(const QString &baseName, const QString &variant, const QString &explicitPath = QString())
{
    if (!explicitPath.isEmpty())
        return QFileInfo(explicitPath).isDir() ? explicitPath : QString();
    const QString theme = baseName + QLatin1Char('-') + variant;
    const QString home = QDir::homePath();
    for (const QString &root : {
             home + QStringLiteral("/.local/share/icons"),
             home + QStringLiteral("/.icons"),
             QStringLiteral("/usr/share/icons"),
         }) {
        const QString cand = root + QLatin1Char('/') + theme;
        if (QFileInfo(cand).isDir())
            return cand;
    }
    return QString();
}

bool excludedAppStem(const QString &stem)
{
    return stem.isEmpty() || stem.startsWith(QLatin1String("folder")) ||
           stem.startsWith(QLatin1String("user-trash")) || stem.endsWith(QLatin1String("-symbolic"));
}

QSet<QString> installedAppIconNames()
{
    const QString home = QDir::homePath();
    const QStringList appDirs{
        home + QStringLiteral("/.local/share/applications"),
        QStringLiteral("/usr/share/applications"),
        home + QStringLiteral("/.local/share/flatpak/exports/share/applications"),
        QStringLiteral("/var/lib/flatpak/exports/share/applications"),
        QStringLiteral("/var/lib/snapd/desktop/applications"),
    };

    QSet<QString> names;
    for (const QString &dirPath : appDirs) {
        QDir dir(dirPath);
        if (!dir.exists())
            continue;
        const QStringList files = dir.entryList({QStringLiteral("*.desktop")}, QDir::Files | QDir::Readable);
        for (const QString &fn : files) {
            const QString icon = FileUtils::readIniSection(dir.filePath(fn), QStringLiteral("[Desktop Entry]"))
                                     .value(QStringLiteral("Icon"))
                                     .trimmed();
            if (!icon.isEmpty() && !icon.contains(QLatin1Char('/')) && !excludedAppStem(icon))
                names.insert(icon);
        }
    }
    return names;
}

bool findAppIconSource(const QString &name, const QString &darkThemeDir, QString &outPath, bool &outIsSvg)
{
    const QString home = QDir::homePath();
    const QStringList hicolorRoots{
        home + QStringLiteral("/.local/share/icons/hicolor"),
        home + QStringLiteral("/.local/share/flatpak/exports/share/icons/hicolor"),
        QStringLiteral("/var/lib/flatpak/exports/share/icons/hicolor"),
        QStringLiteral("/usr/share/icons/hicolor"),
    };
    const QStringList pixmapDirs{
        QStringLiteral("/usr/share/pixmaps"),
        home + QStringLiteral("/.local/share/pixmaps"),
    };

    for (const QString &root : hicolorRoots) {
        const QString p = root + QStringLiteral("/scalable/apps/") + name + QStringLiteral(".svg");
        if (QFileInfo(p).isFile()) {
            outPath = p;
            outIsSvg = true;
            return true;
        }
    }
    for (const QString &pdir : pixmapDirs) {
        const QString p = pdir + QLatin1Char('/') + name + QStringLiteral(".svg");
        if (QFileInfo(p).isFile()) {
            outPath = p;
            outIsSvg = true;
            return true;
        }
    }
    if (!darkThemeDir.isEmpty()) {
        const QString p = darkThemeDir + QStringLiteral("/apps/scalable/") + name + QStringLiteral(".svg");
        if (QFileInfo(p).isFile()) {
            outPath = p;
            outIsSvg = true;
            return true;
        }
    }

    for (const QLatin1String sz : {QLatin1String("512x512"), QLatin1String("256x256"), QLatin1String("192x192"),
                                   QLatin1String("128x128"), QLatin1String("96x96"), QLatin1String("64x64"),
                                   QLatin1String("48x48"), QLatin1String("scalable")}) {
        for (const QString &root : hicolorRoots) {
            const QString p = root + QLatin1Char('/') + sz + QStringLiteral("/apps/") + name + QStringLiteral(".png");
            if (QFileInfo(p).isFile()) {
                outPath = p;
                outIsSvg = false;
                return true;
            }
        }
    }
    for (const QString &pdir : pixmapDirs) {
        const QString p = pdir + QLatin1Char('/') + name + QStringLiteral(".png");
        if (QFileInfo(p).isFile()) {
            outPath = p;
            outIsSvg = false;
            return true;
        }
    }
    for (const QLatin1String sz : {QLatin1String("64"), QLatin1String("48"), QLatin1String("32")}) {
        const QString p = QStringLiteral("/usr/share/icons/breeze/apps/") + sz + QLatin1Char('/') + name + QStringLiteral(".svg");
        if (QFileInfo(p).isFile()) {
            outPath = p;
            outIsSvg = true;
            return true;
        }
    }
    return false;
}

void collectBaseTasks(const QString &baseDir, const QString &lightRoot, const QString &darkRoot,
                      std::vector<IconTask> &tasks, std::vector<SymlinkSpec> &symlinks, QSet<QString> &seenStems)
{
    const QDir scalable(baseDir + QStringLiteral("/apps/scalable"));
    if (scalable.exists()) {
        const QFileInfoList entries = scalable.entryInfoList(QDir::Files | QDir::NoDotAndDotDot, QDir::Name);
        for (const QFileInfo &fi : entries) {
            if (fi.suffix().compare(QLatin1String("svg"), Qt::CaseInsensitive) != 0)
                continue;
            const QString stem = fi.completeBaseName();
            if (excludedAppStem(stem))
                continue;
            if (fi.isSymLink()) {
                const QString resolved = fi.canonicalFilePath();
                if (resolved.isEmpty())
                    continue;
                const QString targetStem = QFileInfo(resolved).completeBaseName();
                if (targetStem != stem && !excludedAppStem(targetStem)) {
                    symlinks.push_back({stem + QStringLiteral(".png"), targetStem + QStringLiteral(".png")});
                    seenStems.insert(stem);
                }
                continue;
            }
            seenStems.insert(stem);
            tasks.push_back({
                fi.absoluteFilePath(),
                lightRoot + QStringLiteral("/apps/192/") + stem + QStringLiteral(".png"),
                darkRoot + QStringLiteral("/apps/192/") + stem + QStringLiteral(".png"),
                true,
                false,
            });
        }
    }

    for (const QLatin1String sz : {QLatin1String("512"), QLatin1String("256"), QLatin1String("128"),
                                   QLatin1String("96"), QLatin1String("64"), QLatin1String("48"), QLatin1String("32")}) {
        const QDir sdir(baseDir + QStringLiteral("/apps/") + sz);
        if (!sdir.exists())
            continue;
        const QFileInfoList entries = sdir.entryInfoList(QDir::Files | QDir::NoDotAndDotDot, QDir::Name);
        for (const QFileInfo &fi : entries) {
            if (fi.isSymLink() || fi.suffix().compare(QLatin1String("png"), Qt::CaseInsensitive) != 0)
                continue;
            const QString stem = fi.completeBaseName();
            if (seenStems.contains(stem) || excludedAppStem(stem))
                continue;
            seenStems.insert(stem);
            tasks.push_back({
                fi.absoluteFilePath(),
                lightRoot + QStringLiteral("/apps/192/") + stem + QStringLiteral(".png"),
                darkRoot + QStringLiteral("/apps/192/") + stem + QStringLiteral(".png"),
                false,
                false,
            });
        }
    }
}

void collectAppTasks(QSet<QString> &existingApps, const QString &lightRoot, const QString &darkRoot,
                     const QString &darkThemeDir, std::vector<IconTask> &tasks)
{
    QStringList names = installedAppIconNames().values();
    names.sort();
    for (const QString &name : std::as_const(names)) {
        if (existingApps.contains(name))
            continue;
        QString srcPath;
        bool isSvg = false;
        if (!findAppIconSource(name, darkThemeDir, srcPath, isSvg))
            continue;
        tasks.push_back({
            srcPath,
            lightRoot + QStringLiteral("/apps/192/") + name + QStringLiteral(".png"),
            darkRoot + QStringLiteral("/apps/192/") + name + QStringLiteral(".png"),
            isSvg,
            true,
        });
        existingApps.insert(name);
    }
}

void runTasksParallel(const std::vector<IconTask> &tasks, int jobs, int &okOut, int &failedOut)
{
    if (tasks.empty())
        return;

    // Warm glass maps on the main thread before spawning workers.
    (void)glassMaps192();

    const int threads = std::max(1, std::min(jobs > 0 ? jobs : QThread::idealThreadCount(), static_cast<int>(tasks.size())));
    QThreadPool pool;
    pool.setMaxThreadCount(threads);

    std::atomic<size_t> nextIdx{0};
    std::atomic<int> ok{0};
    std::atomic<int> failed{0};

    for (int t = 0; t < threads; ++t) {
        pool.start([&] {
            while (true) {
                const size_t i = nextIdx.fetch_add(1, std::memory_order_relaxed);
                if (i >= tasks.size())
                    break;
                if (processOne(tasks[i]))
                    ok.fetch_add(1, std::memory_order_relaxed);
                else
                    failed.fetch_add(1, std::memory_order_relaxed);
            }
        });
    }
    pool.waitForDone();
    okOut = ok.load();
    failedOut = failed.load();
}

void writeIndexTheme(const QString &path, const QString &name, const QString &mode, const QString &base,
                     const QString &inherits)
{
    const QString text = QStringLiteral(
                             "[Icon Theme]\n"
                             "Name=%1\n"
                             "Comment=Clear (%2) app icons built from %3\n"
                             "Inherits=%4\n"
                             "Example=folder\n\n"
                             "DisplayDepth=32\n"
                             "DesktopDefault=48\n"
                             "DesktopSizes=16,22,32,48,64,96,128,256\n"
                             "PanelDefault=48\n"
                             "PanelSizes=16,22,32,48,64,96,128,256\n"
                             "FollowsColorScheme=true\n"
                             "KDE-Extensions=.png,.svg\n\n"
                             "Directories=apps/192\n"
                             "ScaledDirectories=apps@2x/192\n\n"
                             "[apps/192]\n"
                             "Size=192\n"
                             "Context=Applications\n"
                             "Type=Scalable\n"
                             "MinSize=16\n"
                             "MaxSize=512\n\n"
                             "[apps@2x/192]\n"
                             "Size=192\n"
                             "Scale=2\n"
                             "Context=Applications\n"
                             "Type=Scalable\n"
                             "MinSize=16\n"
                             "MaxSize=512\n")
                             .arg(name, mode, base, inherits);
    QSaveFile f(path);
    if (f.open(QIODevice::WriteOnly | QIODevice::Text)) {
        f.write(text.toUtf8());
        f.commit();
    }
}

void updateGtkCache(const QString &themeDir)
{
    const QString bin = QStandardPaths::findExecutable(QStringLiteral("gtk-update-icon-cache"));
    if (bin.isEmpty())
        return;
    QProcess proc;
    proc.setStandardOutputFile(QProcess::nullDevice());
    proc.setStandardErrorFile(QProcess::nullDevice());
    proc.start(bin, {QStringLiteral("-f"), QStringLiteral("-t"), themeDir});
    proc.waitForFinished(15000);
}

void touchFile(const QString &path)
{
    QFile f(path);
    if (f.open(QIODevice::ReadWrite | QIODevice::ExistingOnly)) {
        f.setFileTime(QDateTime::currentDateTime(), QFileDevice::FileModificationTime);
        f.close();
    }
}

QString resolvedDest(const ClearIconBuilder::Options &opts)
{
    return opts.destDir.isEmpty() ? (QDir::homePath() + QStringLiteral("/.local/share/icons")) : opts.destDir;
}

} // namespace

ClearIconBuilder::Result ClearIconBuilder::buildAll(const Options &opts)
{
    Result res;
    const QString dest = resolvedDest(opts);
    if (!QDir().mkpath(dest)) {
        res.error = QStringLiteral("cannot create destination directory: %1").arg(dest);
        return res;
    }

    QLockFile lock(dest + QStringLiteral("/.") + opts.baseName + QStringLiteral("-Clear.lock"));
    lock.setStaleLockTime(600000);
    if (!lock.tryLock(0)) {
        res.ok = true;
        res.skippedLocked = true;
        return res;
    }

    const QString sourceDir = findBaseTheme(opts.baseName, QStringLiteral("Light"), opts.sourceDir);
    if (sourceDir.isEmpty()) {
        res.error = QStringLiteral("base theme not found: %1-Light").arg(opts.baseName);
        return res;
    }
    const QString darkSourceDir = findBaseTheme(opts.baseName, QStringLiteral("Dark"));

    const QString lightName = opts.baseName + QStringLiteral("-Clear-Light");
    const QString darkName = opts.baseName + QStringLiteral("-Clear-Dark");
    const QString lightTmp = dest + QStringLiteral("/.") + lightName + QStringLiteral(".building");
    const QString darkTmp = dest + QStringLiteral("/.") + darkName + QStringLiteral(".building");
    const QString lightFinal = dest + QLatin1Char('/') + lightName;
    const QString darkFinal = dest + QLatin1Char('/') + darkName;

    for (const QString &tmp : {lightTmp, darkTmp}) {
        QDir(tmp).removeRecursively();
        if (!QDir().mkpath(tmp + QStringLiteral("/apps/192"))) {
            res.error = QStringLiteral("cannot create staging dir: %1").arg(tmp);
            return res;
        }
        QFile::link(QStringLiteral("apps"), tmp + QStringLiteral("/apps@2x"));
    }

    const QString baseLabel = QFileInfo(sourceDir).fileName();
    writeIndexTheme(lightTmp + QStringLiteral("/index.theme"), lightName, QStringLiteral("Light"), baseLabel,
                    opts.baseName + QStringLiteral("-Light,breeze,hicolor"));
    writeIndexTheme(darkTmp + QStringLiteral("/index.theme"), darkName, QStringLiteral("Dark"), baseLabel,
                    opts.baseName + QStringLiteral("-Dark,breeze,hicolor"));

    std::vector<IconTask> tasks;
    std::vector<SymlinkSpec> symlinks;
    QSet<QString> seenStems;
    collectBaseTasks(sourceDir, lightTmp, darkTmp, tasks, symlinks, seenStems);
    if (opts.includeApps)
        collectAppTasks(seenStems, lightTmp, darkTmp, darkSourceDir, tasks);

    runTasksParallel(tasks, opts.jobs, res.rendered, res.failed);

    for (const SymlinkSpec &sym : symlinks) {
        for (const QString &root : {lightTmp, darkTmp}) {
            const QString dst = root + QStringLiteral("/apps/192/") + sym.linkName;
            const QString target = root + QStringLiteral("/apps/192/") + sym.targetName;
            if (!QFileInfo::exists(dst) && QFileInfo::exists(target)) {
                if (QFile::link(sym.targetName, dst) && root == lightTmp)
                    ++res.symlinks;
            }
        }
    }

    auto swapDir = [&](const QString &tmp, const QString &finalDir) {
        const QString oldDir = dest + QStringLiteral("/.") + QFileInfo(finalDir).fileName() + QStringLiteral(".old");
        QDir(oldDir).removeRecursively();
        if (QFileInfo::exists(finalDir))
            QDir().rename(finalDir, oldDir);
        if (!QDir().rename(tmp, finalDir)) {
            if (QFileInfo::exists(oldDir))
                QDir().rename(oldDir, finalDir);
            return false;
        }
        QDir(oldDir).removeRecursively();
        updateGtkCache(finalDir);
        return true;
    };

    if (!swapDir(lightTmp, lightFinal) || !swapDir(darkTmp, darkFinal)) {
        res.error = QStringLiteral("failed to swap Clear icon themes into place");
        return res;
    }

    res.ok = true;
    return res;
}

ClearIconBuilder::Result ClearIconBuilder::syncInstalledApps(const Options &opts)
{
    Result res;
    const QString dest = resolvedDest(opts);
    const QString lightFinal = dest + QLatin1Char('/') + opts.baseName + QStringLiteral("-Clear-Light");
    const QString darkFinal = dest + QLatin1Char('/') + opts.baseName + QStringLiteral("-Clear-Dark");
    const QDir lightApps(lightFinal + QStringLiteral("/apps/192"));
    const QDir darkApps(darkFinal + QStringLiteral("/apps/192"));
    if (!lightApps.exists() || !darkApps.exists()) {
        res.ok = true;
        return res;
    }

    QLockFile lock(dest + QStringLiteral("/.") + opts.baseName + QStringLiteral("-Clear.lock"));
    lock.setStaleLockTime(600000);
    if (!lock.tryLock(0)) {
        res.ok = true;
        res.skippedLocked = true;
        return res;
    }

    QSet<QString> existingLight;
    for (const QFileInfo &fi : lightApps.entryInfoList(QDir::Files | QDir::NoDotAndDotDot))
        existingLight.insert(fi.completeBaseName());
    QSet<QString> existing;
    for (const QFileInfo &fi : darkApps.entryInfoList(QDir::Files | QDir::NoDotAndDotDot)) {
        const QString stem = fi.completeBaseName();
        if (existingLight.contains(stem))
            existing.insert(stem);
    }

    std::vector<IconTask> tasks;
    const QString darkSourceDir = findBaseTheme(opts.baseName, QStringLiteral("Dark"));
    collectAppTasks(existing, lightFinal, darkFinal, darkSourceDir, tasks);
    if (tasks.empty()) {
        res.ok = true;
        return res;
    }

    runTasksParallel(tasks, opts.jobs, res.rendered, res.failed);

    if (res.rendered > 0) {
        touchFile(lightFinal + QStringLiteral("/index.theme"));
        touchFile(darkFinal + QStringLiteral("/index.theme"));
        updateGtkCache(lightFinal);
        updateGtkCache(darkFinal);
    }

    res.ok = true;
    return res;
}

ClearIconBuilder::Result ClearIconBuilder::ensureThemes(const Options &opts)
{
    const QString dest = resolvedDest(opts);
    const QString lightApps = dest + QLatin1Char('/') + opts.baseName + QStringLiteral("-Clear-Light/apps/192");
    const QString darkApps = dest + QLatin1Char('/') + opts.baseName + QStringLiteral("-Clear-Dark/apps/192");
    if (QFileInfo(lightApps).isDir() && QFileInfo(darkApps).isDir())
        return syncInstalledApps(opts);
    return buildAll(opts);
}

QImage ClearIconBuilder::renderFile(const QString &path, bool dark)
{
    const QString suffix = QFileInfo(path).suffix().toLower();
    IconTask task;
    task.srcPath = path;
    task.isSvg = suffix == QLatin1String("svg") || suffix == QLatin1String("svgz");
    task.normalize = true;
    const SplitResult sr = splitTask(task);
    if (sr.original.isNull())
        return QImage();
    return renderClear(sr, dark);
}
