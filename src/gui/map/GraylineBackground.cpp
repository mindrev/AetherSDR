#include "GraylineBackground.h"

#include "SolarTerminator.h"
#include "core/ThemeManager.h"

#include <QDataStream>
#include <QDebug>
#include <QFile>
#include <QImageReader>
#include <QPainter>
#include <QPainterPath>
#include <QRadialGradient>
#include <QtMath>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <vector>

namespace AetherSDR::GraylineBackground {

namespace {

constexpr char kLandResource[] = ":/maps/world_land_50m.bin";
constexpr quint32 kMaxRings = 100000;
constexpr quint32 kMaxRingPoints = 1000000;

// Night ramp bounds as sin(solar elevation). Full daylight down to +0.5 deg
// (the sun's disc touching the horizon), full night at -12 deg (end of
// nautical twilight); the band between is the grayline.
const double kDayDot = std::sin(qDegreesToRadians(0.5));
const double kNightDot = std::sin(qDegreesToRadians(-12.0));

struct LandShape {
    QPainterPath path;   // x = longitude, y = -latitude (north up), degrees
    int rings{0};
};

// File layout (little-endian): "AGL1", u32 ringCount, then per ring
// u32 pointCount followed by pointCount x (i16 lon*100, i16 lat*100).
// Generated from Natural Earth ne_50m_land (public domain).
LandShape loadLand()
{
    LandShape shape;
    shape.path.setFillRule(Qt::OddEvenFill);

    QFile file(QString::fromLatin1(kLandResource));
    if (!file.open(QIODevice::ReadOnly)) {
        qWarning() << "GraylineBackground: cannot open" << kLandResource;
        return shape;
    }
    QDataStream in(&file);
    in.setByteOrder(QDataStream::LittleEndian);

    char magic[4] = {};
    if (in.readRawData(magic, 4) != 4 || std::memcmp(magic, "AGL1", 4) != 0) {
        qWarning() << "GraylineBackground: bad land data header";
        return shape;
    }
    quint32 ringCount = 0;
    in >> ringCount;
    if (ringCount > kMaxRings) {
        qWarning() << "GraylineBackground: implausible ring count" << ringCount;
        return shape;
    }

    QPainterPath path;
    path.setFillRule(Qt::OddEvenFill);
    int loaded = 0;
    for (quint32 r = 0; r < ringCount && in.status() == QDataStream::Ok; ++r) {
        quint32 n = 0;
        in >> n;
        if (n > kMaxRingPoints) {
            break;
        }
        QPolygonF ring;
        ring.reserve(static_cast<int>(n));
        for (quint32 i = 0; i < n; ++i) {
            qint16 lon = 0;
            qint16 lat = 0;
            in >> lon >> lat;
            ring.append(QPointF(lon / 100.0, -lat / 100.0));
        }
        if (in.status() != QDataStream::Ok) {
            break;
        }
        if (ring.size() >= 3) {
            path.addPolygon(ring);
            path.closeSubpath();
            ++loaded;
        }
    }
    if (in.status() != QDataStream::Ok) {
        qWarning() << "GraylineBackground: truncated land data after"
                   << loaded << "rings";
    }
    shape.path = path;
    shape.rings = loaded;
    return shape;
}

const LandShape& land()
{
    static const LandShape shape = loadLand();
    return shape;
}

QColor tokenOr(const ThemeManager& theme, const char* token, QColor fallback)
{
    const QColor c = theme.color(QString::fromLatin1(token));
    return c.isValid() ? c : fallback;
}

// Map-space transform: (lon, -lat) degrees -> pixel coordinates of `size`.
QTransform mapTransform(const QSize& size)
{
    QTransform t;
    t.scale(size.width() / 360.0, size.height() / 180.0);
    t.translate(180.0, 90.0);
    return t;
}

void paintGraticule(QPainter& p, const QSize& size, const QColor& color)
{
    QPen pen(color);
    pen.setCosmetic(true);
    pen.setWidthF(1.0);
    p.setPen(pen);
    const double w = size.width();
    const double h = size.height();
    for (int lon = -150; lon <= 150; lon += 30) {
        const double x = (lon + 180.0) / 360.0 * w;
        p.drawLine(QPointF(x, 0.0), QPointF(x, h));
    }
    for (int lat = -60; lat <= 60; lat += 30) {
        const double y = (90.0 - lat) / 180.0 * h;
        p.drawLine(QPointF(0.0, y), QPointF(w, y));
    }
}

QImage nightLayer(const QSize& size, const SolarTerminator::Position& sun,
                  const QColor& night)
{
    QImage layer(size, QImage::Format_ARGB32_Premultiplied);
    const int w = size.width();
    const int h = size.height();

    // dot = sin(lat) sin(dec) + cos(lat) cos(dec) cos(lon - subsolarLon):
    // precompute the column and row factors so the inner loop is one FMA.
    std::vector<double> cosHourAngle(static_cast<size_t>(w));
    for (int x = 0; x < w; ++x) {
        const double lon = qDegreesToRadians((x + 0.5) / w * 360.0 - 180.0);
        cosHourAngle[static_cast<size_t>(x)] = std::cos(lon - sun.subsolarLonRad);
    }
    const double sinDec = std::sin(sun.declinationRad);
    const double cosDec = std::cos(sun.declinationRad);
    const int maxAlpha = night.alpha();

    for (int y = 0; y < h; ++y) {
        const double lat = qDegreesToRadians(90.0 - (y + 0.5) / h * 180.0);
        const double a = std::sin(lat) * sinDec;
        const double b = std::cos(lat) * cosDec;
        auto* line = reinterpret_cast<QRgb*>(layer.scanLine(y));
        for (int x = 0; x < w; ++x) {
            const double f = nightFactor(a + b * cosHourAngle[static_cast<size_t>(x)]);
            const int alpha = qRound(f * maxAlpha);
            line[x] = qPremultiply(qRgba(night.red(), night.green(),
                                         night.blue(), alpha));
        }
    }
    return layer;
}

void paintSun(QPainter& p, const QSize& size, const SolarTerminator::Position& sun,
              const QColor& color)
{
    const double lonDeg = qRadiansToDegrees(sun.subsolarLonRad);
    const double latDeg = qRadiansToDegrees(sun.declinationRad);
    const QPointF centre((lonDeg + 180.0) / 360.0 * size.width(),
                         (90.0 - latDeg) / 180.0 * size.height());
    const double glow = std::max(8.0, size.height() * 0.09);

    QRadialGradient g(centre, glow);
    QColor inner = color;
    inner.setAlphaF(0.55);
    QColor outer = color;
    outer.setAlpha(0);
    g.setColorAt(0.0, inner);
    g.setColorAt(1.0, outer);
    p.setPen(Qt::NoPen);
    p.setBrush(g);
    p.drawEllipse(centre, glow, glow);

    const double core = std::max(3.0, glow * 0.28);
    p.setBrush(color);
    p.drawEllipse(centre, core, core);
}

} // namespace

bool isGraylineSetting(const QString& value)
{
    return value.startsWith(QLatin1String(kSettingValue));
}

QString settingFor(const QString& mapImagePath)
{
    return QString::fromLatin1(kSettingValue) + mapImagePath;
}

QString mapImagePath(const QString& value)
{
    if (!isGraylineSetting(value)) {
        return {};
    }
    return value.mid(int(std::strlen(kSettingValue)));
}

QImage loadMapImage(const QString& path)
{
    if (path.isEmpty()) {
        return {};
    }
    QImageReader reader(path);
    reader.setAutoTransform(true);
    // Decode straight at the reduced size where the format allows it, so a
    // 21600 px Blue Marble never has to fit in memory at full resolution.
    const QSize full = reader.size();
    if (full.isValid() && full.width() > kMaxMapImageWidth) {
        reader.setScaledSize(full.scaled(kMaxMapImageWidth, kMaxMapImageWidth,
                                         Qt::KeepAspectRatio));
    }
    QImage image = reader.read();
    if (image.isNull()) {
        qWarning() << "GraylineBackground: cannot read map image" << path
                   << reader.errorString();
        return {};
    }
    if (image.width() > kMaxMapImageWidth) {
        image = image.scaledToWidth(kMaxMapImageWidth, Qt::SmoothTransformation);
    }
    if (std::abs(image.width() - 2 * image.height()) > image.height() / 10) {
        qWarning() << "GraylineBackground: map image" << path << "is"
                   << image.size() << "- expected a 2:1 world map; it will be stretched";
    }
    return image.convertToFormat(QImage::Format_ARGB32_Premultiplied);
}

Palette Palette::fromTheme()
{
    const auto& theme = ThemeManager::instance();
    Palette palette;
    palette.ocean = tokenOr(theme, "color.grayline.ocean", QColor(0x0b, 0x22, 0x3d));
    palette.land  = tokenOr(theme, "color.grayline.land",  QColor(0x2f, 0x5a, 0x34));
    palette.coast = tokenOr(theme, "color.grayline.coast", QColor(0x7f, 0xa8, 0x8a));
    palette.grid  = tokenOr(theme, "color.grayline.grid",  QColor(0xff, 0xff, 0xff, 0x22));
    palette.night = tokenOr(theme, "color.grayline.night", QColor(0x00, 0x03, 0x10, 0xb4));
    palette.sun   = tokenOr(theme, "color.grayline.sun",   QColor(0xff, 0xd8, 0x4a));
    return palette;
}

double nightFactor(double dot)
{
    if (dot >= kDayDot) {
        return 0.0;
    }
    if (dot <= kNightDot) {
        return 1.0;
    }
    const double t = (kDayDot - dot) / (kDayDot - kNightDot);
    return t * t * (3.0 - 2.0 * t);   // smoothstep: soft edges on the band
}

int landRingCount()
{
    return land().rings;
}

QImage render(const QSize& size, const QDateTime& when, const Palette& palette,
              const QImage& dayMap)
{
    if (size.isEmpty()) {
        return {};
    }
    QImage image(size, QImage::Format_ARGB32_Premultiplied);
    image.fill(palette.ocean);

    QPainter p(&image);
    p.setRenderHint(QPainter::Antialiasing, true);

    if (!dayMap.isNull()) {
        // The user's picture is the whole daytime map.
        p.setRenderHint(QPainter::SmoothPixmapTransform, true);
        p.drawImage(QRect(QPoint(0, 0), size), dayMap);
    } else {
        // Land, then coastline, in map space.
        p.save();
        p.setTransform(mapTransform(size));
        QPen coastPen(palette.coast);
        coastPen.setCosmetic(true);
        coastPen.setWidthF(1.0);
        p.setPen(coastPen);
        p.setBrush(palette.land);
        p.drawPath(land().path);
        p.restore();
    }

    paintGraticule(p, size, palette.grid);

    const SolarTerminator::Position sun = SolarTerminator::positionAt(when);
    p.drawImage(0, 0, nightLayer(size, sun, palette.night));
    paintSun(p, size, sun, palette.sun);
    p.end();
    return image;
}

} // namespace AetherSDR::GraylineBackground
