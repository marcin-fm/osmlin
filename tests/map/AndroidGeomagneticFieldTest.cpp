#include "../../src/map/AndroidGeomagneticField.h"

#include <cmath>
#include <cstdio>

int main()
{
    struct Vector { float lat, lon, alt; std::int64_t time; float declination, inclination, strength; };
    // Measured on the android-sym framework GeomagneticField, not inferred from coefficients.
    constexpr Vector vectors[] = {
        {0, 0, 0, 1577836800000LL, -4.66834068f, -30.11087227f, 31937.8750f},
        {49.6116f, 6.1319f, 300, 1767225600000LL, 3.15897036f, 65.30763245f, 48891.6758f},
        {40.7128f, -74.0060f, 10, 1796428800000LL, -12.47502422f, 65.46234894f, 50794.7617f},
        {-33.8688f, 151.2093f, 100, 1796428800000LL, 12.92483616f, -64.47958374f, 57055.1836f},
        {80, 0, 0, 1796428800000LL, 2.32674360f, 83.28571320f, 55282.8555f},
        {49.6116f, 6.1319f, 10000, 1796428800000LL, 3.29975533f, 65.30636597f, 48716.6172f}
    };
    bool ok = true;
    for (const auto &v : vectors) {
        const auto f = AndroidGeomagneticField::calculate(v.lat, v.lon, v.alt, v.time);
        const float inclination = static_cast<float>(std::atan2(f.z, static_cast<float>(std::hypot(f.x, f.y))) * 180.0 / 3.14159265358979323846);
        const float strength = std::sqrt(f.x*f.x + f.y*f.y + f.z*f.z);
        const float d = std::abs(f.declination() - v.declination);
        const float i = std::abs(inclination - v.inclination);
        const float s = std::abs(strength - v.strength);
        std::printf("%.4f %.4f: declination error %.8f deg, inclination error %.8f deg, strength error %.5f nT\n", v.lat, v.lon, d, i, s);
        ok &= d <= 0.001f && i <= 0.001f && s <= 0.1f;
    }
    // Independent NOAA WMM2020 test values, rounded to 0.1 nT:
    // https://www.ngdc.noaa.gov/geomag/WMM/data/WMM2020/WMM2020COF.zip
    // WMM2020COF/WMM2020_TEST_VALUES.txt: date, ellipsoid height (km),
    // geodetic lat/lon, and X/Y/Z (nT). These test WMM, not ROM parity.
    struct NoaaVector { float lat, lon, alt; std::int64_t time; float x, y, z; };
    constexpr NoaaVector noaa[] = {
        {89, -121, 28000, 1577836800000LL, -575.7f, -1396.0f, 56082.3f},
        {-87, 38, 72000, 1656676800000LL, 7132.3f, -15063.2f, -48550.5f}
    };
    for (const auto &v : noaa) {
        const auto f = AndroidGeomagneticField::calculate(v.lat, v.lon, v.alt, v.time);
        const auto dx = std::abs(f.x - v.x), dy = std::abs(f.y - v.y), dz = std::abs(f.z - v.z);
        std::printf("NOAA %.1f %.1f: X/Y/Z errors %.3f %.3f %.3f nT\n", v.lat, v.lon, dx, dy, dz);
        ok &= dx <= 1.0f && dy <= 1.0f && dz <= 1.0f;
    }
    return ok ? 0 : 1;
}
