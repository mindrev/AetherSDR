// GraylineBackground: the live world-map panadapter background with the
// real-time solar terminator. Verifies the bundled land data loads, the
// night ramp is monotonic across twilight, the theme tokens resolve, and a
// render puts day and night on the correct sides of the planet.

#include "gui/map/GraylineBackground.h"
#include "core/ThemeManager.h"

#include <QApplication>
#include <QTest>
#include <QTemporaryDir>
#include <QTimeZone>

using namespace AetherSDR;

namespace {

// Pixel for (lon, lat) in an equirectangular image of `size`.
QPoint pixelAt(const QSize& size, double lonDeg, double latDeg)
{
    return { qBound(0, int((lonDeg + 180.0) / 360.0 * size.width()), size.width() - 1),
             qBound(0, int((90.0 - latDeg) / 180.0 * size.height()), size.height() - 1) };
}

int brightness(QRgb c)
{
    return qRed(c) + qGreen(c) + qBlue(c);
}

} // namespace

class GraylineBackgroundTest : public QObject {
    Q_OBJECT

private slots:
    void settingValueIsRecognised()
    {
        QVERIFY(GraylineBackground::isGraylineSetting(
            QString::fromLatin1(GraylineBackground::kSettingValue)));
        QVERIFY(!GraylineBackground::isGraylineSetting(QStringLiteral("none")));
        QVERIFY(!GraylineBackground::isGraylineSetting(QStringLiteral(":/bg-default.jpg")));
        QVERIFY(!GraylineBackground::isGraylineSetting(QString()));
    }

    void mapImagePathRoundTrips()
    {
        QCOMPARE(GraylineBackground::settingFor(), QStringLiteral("grayline:"));
        QVERIFY(GraylineBackground::mapImagePath(GraylineBackground::settingFor()).isEmpty());
        const QString path = QStringLiteral("C:/Maps/blue marble.jpg");
        const QString value = GraylineBackground::settingFor(path);
        QVERIFY(GraylineBackground::isGraylineSetting(value));
        QCOMPARE(GraylineBackground::mapImagePath(value), path);
        QVERIFY(GraylineBackground::mapImagePath(QStringLiteral("C:/x.jpg")).isEmpty());
    }

    void mapImageIsCappedAndUnreadableIsNull()
    {
        QVERIFY(GraylineBackground::loadMapImage(QString()).isNull());
        QVERIFY(GraylineBackground::loadMapImage(
            QStringLiteral("/nonexistent/map.png")).isNull());

        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString big = dir.filePath(QStringLiteral("big.png"));
        QImage source(8192, 4096, QImage::Format_RGB32);
        source.fill(Qt::darkBlue);
        QVERIFY(source.save(big));
        const QImage loaded = GraylineBackground::loadMapImage(big);
        QCOMPARE(loaded.width(), GraylineBackground::kMaxMapImageWidth);
        QCOMPARE(loaded.height(), GraylineBackground::kMaxMapImageWidth / 2);
    }

    void dayMapReplacesDrawnMapAndIsShaded()
    {
        // A flat magenta "photo": daylight pixels keep it, night ones darken.
        const QSize size(720, 360);
        QImage day(size, QImage::Format_ARGB32_Premultiplied);
        day.fill(QColor(255, 0, 255));
        auto palette = GraylineBackground::Palette::fromTheme();
        palette.grid = Qt::transparent;
        palette.night.setAlpha(255);
        const QDateTime when(QDate(2026, 3, 20), QTime(12, 0), QTimeZone::utc());
        const QImage image = GraylineBackground::render(size, when, palette, day);

        const QRgb lit = image.pixel(pixelAt(size, 40.0, 30.0));     // Middle East, afternoon
        const QRgb dark = image.pixel(pixelAt(size, -170.0, 10.0));  // Pacific, midnight
        QCOMPARE(QColor(lit), QColor(255, 0, 255));                  // picture shown as-is
        QVERIFY(brightness(dark) < 40);                              // full-strength night
    }

    void nightAlphaControlsShadowStrength()
    {
        const QSize size(360, 180);
        const QDateTime when(QDate(2026, 3, 20), QTime(12, 0), QTimeZone::utc());
        auto light = GraylineBackground::Palette::fromTheme();
        auto heavy = light;
        light.night.setAlpha(0);
        heavy.night.setAlpha(255);
        const QPoint midnight = pixelAt(size, -165.0, -5.0);
        const QPoint noon = pixelAt(size, -20.0, -5.0);  // Atlantic, off the grid and the sun glyph
        const QImage a = GraylineBackground::render(size, when, light);
        const QImage b = GraylineBackground::render(size, when, heavy);
        // Night slider at 0: the night side looks like the day side.
        QCOMPARE(a.pixel(midnight), a.pixel(noon));
        QVERIFY(brightness(b.pixel(midnight)) < brightness(a.pixel(midnight)));
    }

    void landDataLoads()
    {
        // Natural Earth ne_50m_land packs to ~1400 rings.
        QVERIFY(GraylineBackground::landRingCount() > 1000);
    }

    void nightRampIsBoundedAndMonotonic()
    {
        QCOMPARE(GraylineBackground::nightFactor(1.0), 0.0);
        QCOMPARE(GraylineBackground::nightFactor(0.05), 0.0);
        QCOMPARE(GraylineBackground::nightFactor(-0.5), 1.0);
        double previous = 0.0;
        for (double dot = 0.02; dot >= -0.25; dot -= 0.005) {
            const double f = GraylineBackground::nightFactor(dot);
            QVERIFY(f >= previous);
            QVERIFY(f >= 0.0 && f <= 1.0);
            previous = f;
        }
    }

    void themeTokensResolve()
    {
        const auto palette = GraylineBackground::Palette::fromTheme();
        QVERIFY(palette.ocean.isValid());
        QVERIFY(palette.land.isValid());
        QVERIFY(palette.night.isValid());
        QVERIFY(palette.night.alpha() > 0);
        QVERIFY(ThemeManager::instance().color(
            QStringLiteral("color.grayline.ocean")).isValid());
        QVERIFY(ThemeManager::instance().color(
            QStringLiteral("color.grayline.sun")).isValid());
    }

    void emptySizeRendersNothing()
    {
        QVERIFY(GraylineBackground::render({}, QDateTime::currentDateTimeUtc(),
                                           GraylineBackground::Palette::fromTheme()).isNull());
    }

    void dayAndNightAreOnTheRightSides()
    {
        // 2026-12-04 17:13 UTC: the sun is over the south-east Pacific off
        // Peru (~81 W, 22 S); Greece is past sunset; the Arctic is in polar
        // night and Antarctica in polar day.
        const QSize size(1800, 320);
        const QDateTime when(QDate(2026, 12, 4), QTime(17, 13), QTimeZone::utc());
        const auto palette = GraylineBackground::Palette::fromTheme();
        const QImage image = GraylineBackground::render(size, when, palette);
        QCOMPARE(image.size(), size);

        const auto at = [&](double lon, double lat) {
            const QPoint p = pixelAt(size, lon, lat);
            return brightness(image.pixel(p));
        };

        // Mid-Atlantic ocean in daylight vs. Indian Ocean at night.
        QVERIFY(at(-30.0, 0.0) > at(80.0, -10.0));
        // Same ocean colour, different hemisphere of the terminator.
        QVERIFY(at(-150.0, -40.0) > at(120.0, -40.0));
        // Polar day (Antarctic interior) vs. polar night (Arctic Ocean).
        QVERIFY(at(0.0, -80.0) > at(0.0, 85.0));
        // Athens is dark at 19:13 local.
        QVERIFY(at(-60.0, -15.0) > at(23.7, 37.9));
    }

    void terminatorMovesWithTime()
    {
        const QSize size(720, 360);
        const auto palette = GraylineBackground::Palette::fromTheme();
        const QDateTime base(QDate(2026, 3, 20), QTime(12, 0), QTimeZone::utc());
        const QImage noon = GraylineBackground::render(size, base, palette);
        const QImage midnight = GraylineBackground::render(size, base.addSecs(12 * 3600), palette);
        // Equator at Greenwich: lit at noon UTC, dark at midnight UTC.
        const QPoint greenwich = pixelAt(size, 0.0, 0.0);
        QVERIFY(brightness(noon.pixel(greenwich)) > brightness(midnight.pixel(greenwich)));
    }
};

int main(int argc, char** argv)
{
    QApplication app(argc, argv);
    GraylineBackgroundTest test;
    return QTest::qExec(&test, argc, argv);
}

#include "grayline_background_test.moc"
