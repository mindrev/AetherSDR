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
// the same way "none" already means "no image". "grayline:" alone selects the
// drawn map; "grayline:<path>" uses that picture as the daytime map instead
// (see mapImagePath()).
inline constexpr char kSettingValue[] = "grayline:";

// How often the shading is recomputed. The terminator moves 0.25 deg/min,
// i.e. under one pixel per minute on a 1440-px-wide map.
inline constexpr int kRefreshIntervalMs = 60 * 1000;

// Default night-side darkness (Display menu "Night" slider, per-pan setting
// "GraylineNight"), 0..100 % of black.
inline constexpr int kDefaultNightPct = 70;

bool isGraylineSetting(const QString& value);

// Builds the setting value; an empty path selects the drawn map.
QString settingFor(const QString& mapImagePath = {});

// The user's map picture from a grayline setting value, or empty for the
// drawn map.
QString mapImagePath(const QString& value);

// Longest side a map picture is kept at once loaded. A full-resolution Blue
// Marble is 21600 x 10800 (~930 MB decoded); 4096 x 2048 is already finer
// than any panadapter and keeps the copy at 32 MB.
inline constexpr int kMaxMapImageWidth = 4096;

// Loads a map picture for use as `dayMap` in render(): downscaled to at most
// kMaxMapImageWidth. Returns a null image when it cannot be read.
QImage loadMapImage(const QString& path);

struct Palette {
    QColor ocean;
    QColor land;
    QColor coast;
    QColor grid;
    QColor night;   // alpha = full-night opacity (the widget overrides it
                    // from the Night slider)
    QColor sun;

    // Resolves the color.grayline.* tokens from the active theme.
    static Palette fromTheme();

    bool operator==(const Palette&) const = default;
};

// Renders the whole map stretched to exactly `size` (not cropped: a
// panadapter is far wider than 2:1, and cropping would cut off the poles
// and most of the grayline). Returns a null image for an empty size.
//
// `dayMap`, when not null, replaces the drawn ocean/land/coastline: an
// equirectangular world picture (180 W..180 E, 90 N..90 S, 2:1) such as NASA
// Blue Marble. It is stretched to `size`; pass it pre-scaled to `size` to
// skip that work on every refresh. The graticule, night shading and sun are
// drawn over it as usual.
QImage render(const QSize& size, const QDateTime& when, const Palette& palette,
              const QImage& dayMap = {});

// Full-night opacity factor (0..1) for a point whose solar-elevation dot
// product (sin of the sun's elevation) is `dot`. Exposed for tests.
double nightFactor(double dot);

// Number of land rings loaded from the bundled resource (0 = load failed).
int landRingCount();

} // namespace AetherSDR::GraylineBackground
