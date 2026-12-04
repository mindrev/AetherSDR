#pragma once

#include <QColor>
#include <QDateTime>
#include <QImage>
#include <QSize>
#include <QString>

// Live world-map panadapter background with the real-time solar terminator
// ("grayline"), in the spirit of the KE9NS PowerSDR map background.
//
// The map is an equirectangular projection drawn from the bundled Natural
// Earth 1:50m land polygons (public domain, :/maps/world_land_50m.bin). The
// night side is shaded from the shared SolarTerminator solar-position model,
// with a soft ramp across civil/nautical twilight so the grayline band itself
// is visible, and the subsolar point is marked with a sun glyph.
//
// The renderer is a pure function of (size, time, palette) so it can be
// unit-tested and re-run by SpectrumWidget on a timer; it holds no widget
// state. The land outline is parsed once and shared.
namespace AetherSDR::GraylineBackground {

// Persisted in the per-pan "BackgroundImage" setting in place of a file path,
// the same way "none" already means "no image".
inline constexpr char kSettingValue[] = "grayline:";

// How often the shading is recomputed. The terminator moves 0.25 deg/min,
// i.e. under one pixel per minute on a 1440-px-wide map.
inline constexpr int kRefreshIntervalMs = 60 * 1000;

bool isGraylineSetting(const QString& value);

struct Palette {
    QColor ocean;
    QColor land;
    QColor coast;
    QColor grid;
    QColor night;   // alpha = full-night opacity
    QColor sun;

    // Resolves the color.grayline.* tokens from the active theme.
    static Palette fromTheme();

    bool operator==(const Palette&) const = default;
};

// Renders the whole map stretched to exactly `size` (not cropped: a
// panadapter is far wider than 2:1, and cropping would cut off the poles
// and most of the grayline). Returns a null image for an empty size.
QImage render(const QSize& size, const QDateTime& when, const Palette& palette);

// Full-night opacity factor (0..1) for a point whose solar-elevation dot
// product (sin of the sun's elevation) is `dot`. Exposed for tests.
double nightFactor(double dot);

// Number of land rings loaded from the bundled resource (0 = load failed).
int landRingCount();

} // namespace AetherSDR::GraylineBackground
