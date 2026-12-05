/*
 * Copyright (C) 2009 The Android Open Source Project
 * Licensed under the Apache License, Version 2.0 (the "License");
 * you may not use this file except in compliance with the License.
 * You may obtain a copy of the License at
 * http://www.apache.org/licenses/LICENSE-2.0
 *
 * Unless required by applicable law or agreed to in writing, software
 * distributed under the License is distributed on an "AS IS" BASIS,
 * WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
 * See the License for the specific language governing permissions and
 * limitations under the License.
 */
// Derived from Android 17.0.0_r1 android/hardware/GeomagneticField.java.
// WMM-2020 coefficients and equations: NOAA US/UK WMM 2020–2025 report.
#include "AndroidGeomagneticField.h"

#include <algorithm>
#include <cmath>

namespace {
constexpr double pi = 3.14159265358979323846;
constexpr float major = 6378.137f;
constexpr float minor = 6356.7523142f;
constexpr float reference = 6371.2f;
constexpr std::int64_t epoch = 1577836800000LL;
constexpr float g[13][13] = {
    {0}, {-29404.5f,-1450.7f}, {-2500.0f,2982.0f,1676.8f},
    {1363.9f,-2381.0f,1236.2f,525.7f}, {903.1f,809.4f,86.2f,-309.4f,47.9f},
    {-234.4f,363.1f,187.8f,-140.7f,-151.2f,13.7f},
    {65.9f,65.6f,73.0f,-121.5f,-36.2f,13.5f,-64.7f},
    {80.6f,-76.8f,-8.3f,56.5f,15.8f,6.4f,-7.2f,9.8f},
    {23.6f,9.8f,-17.5f,-0.4f,-21.1f,15.3f,13.7f,-16.5f,-0.3f},
    {5.0f,8.2f,2.9f,-1.4f,-1.1f,-13.3f,1.1f,8.9f,-9.3f,-11.9f},
    {-1.9f,-6.2f,-0.1f,1.7f,-0.9f,0.6f,-0.9f,1.9f,1.4f,-2.4f,-3.9f},
    {3.0f,-1.4f,-2.5f,2.4f,-0.9f,0.3f,-0.7f,-0.1f,1.4f,-0.6f,0.2f,3.1f},
    {-2.0f,-0.1f,0.5f,1.3f,-1.2f,0.7f,0.3f,0.5f,-0.2f,-0.5f,0.1f,-1.1f,-0.3f}
};
constexpr float h[13][13] = {
    {0},{0,4652.9f},{0,-2991.6f,-734.8f},{0,-82.2f,241.8f,-542.9f},
    {0,282.0f,-158.4f,199.8f,-350.1f},{0,47.7f,208.4f,-121.3f,32.2f,99.1f},
    {0,-19.1f,25.0f,52.7f,-64.4f,9.0f,68.1f},{0,-51.4f,-16.8f,2.3f,23.5f,-2.2f,-27.2f,-1.9f},
    {0,8.4f,-15.3f,12.8f,-11.8f,14.9f,3.6f,-6.9f,2.8f},
    {0,-23.3f,11.1f,9.8f,-5.1f,-6.2f,7.8f,0.4f,-1.5f,9.7f},
    {0,3.4f,-0.2f,3.5f,4.8f,-8.6f,-0.1f,-4.2f,-3.4f,-0.1f,-8.8f},
    {0,0,2.6f,-0.5f,-0.4f,0.6f,-0.2f,-1.7f,-1.6f,-3.0f,-2.0f,-2.6f},
    {0,-1.2f,0.5f,1.3f,-1.8f,0.1f,0.7f,-0.1f,0.6f,0.2f,-0.9f,0,0.5f}
};
constexpr float dg[13][13] = {
    {0},{6.7f,7.7f},{-11.5f,-7.1f,-2.2f},{2.8f,-6.2f,3.4f,-12.2f},
    {-1.1f,-1.6f,-6.0f,5.4f,-5.5f},{-0.3f,0.6f,-0.7f,0.1f,1.2f,1.0f},
    {-0.6f,-0.4f,0.5f,1.4f,-1.4f,0,0.8f},{-0.1f,-0.3f,-0.1f,0.7f,0.2f,-0.5f,-0.8f,1.0f},
    {-0.1f,0.1f,-0.1f,0.5f,-0.1f,0.4f,0.5f,0,0.4f},
    {-0.1f,-0.2f,0,0.4f,-0.3f,0,0.3f,0,0,-0.4f},
    {0,0,0,0.2f,-0.1f,-0.2f,0,-0.1f,-0.2f,-0.1f,0},
    {0,-0.1f,0,0,0,-0.1f,0,0,-0.1f,-0.1f,-0.1f,-0.1f},
    {0,0,0,0,0,0,0,0,0,0,0,0,-0.1f}
};
constexpr float dh[13][13] = {
    {0},{0,-25.1f},{0,-30.2f,-23.9f},{0,5.7f,-1.0f,1.1f},
    {0,0.2f,6.9f,3.7f,-5.6f},{0,0.1f,2.5f,-0.9f,3.0f,0.5f},
    {0,0.1f,-1.8f,-1.4f,0.9f,0.1f,1.0f},{0,0.5f,0.6f,-0.7f,-0.2f,-1.2f,0.2f,0.3f},
    {0,-0.3f,0.7f,-0.2f,0.5f,-0.3f,-0.5f,0.4f,0.1f},
    {0,-0.3f,0.2f,-0.4f,0.4f,0.1f,0,-0.2f,0.5f,0.2f},
    {0,0,0.1f,-0.3f,0.1f,-0.2f,0.1f,0,-0.1f,0.2f,0},
    {0,0,0.1f,0,0.2f,0,0,0.1f,0,-0.1f,0,0},
    {0,0,0,-0.1f,0.1f,0,0,0,0.1f,0,0,0,-0.1f}
};
}

float AndroidGeomagneticField::declination() const
{
    return static_cast<float>(std::atan2(static_cast<double>(y), static_cast<double>(x)) * 180.0 / pi);
}

AndroidGeomagneticField AndroidGeomagneticField::calculate(float lat, float lon, float altitude, std::int64_t timeMillis)
{
    lat = std::min(90.0f - 1e-5f, std::max(-90.0f + 1e-5f, lat));
    const float altitudeKm = altitude / 1000.0f;
    const float a2 = major * major, b2 = minor * minor;
    const double latRad = static_cast<double>(lat) * pi / 180.0;
    const float clat = static_cast<float>(std::cos(latRad));
    const float slat = static_cast<float>(std::sin(latRad));
    const float tlat = slat / clat;
    const float radiusAtLat = static_cast<float>(std::sqrt(static_cast<double>(a2 * clat * clat + b2 * slat * slat)));
    const float gcLat = static_cast<float>(std::atan(static_cast<double>(tlat * (radiusAtLat * altitudeKm + b2) / (radiusAtLat * altitudeKm + a2))));
    const float gcLon = static_cast<float>(static_cast<double>(lon) * pi / 180.0);
    const float radSq = altitudeKm * altitudeKm
        + 2 * altitudeKm * static_cast<float>(std::sqrt(static_cast<double>(a2 * clat * clat + b2 * slat * slat)))
        + (a2 * a2 * clat * clat + b2 * b2 * slat * slat) / (a2 * clat * clat + b2 * slat * slat);
    const float radius = static_cast<float>(std::sqrt(static_cast<double>(radSq)));
    float p[13][13] = {}, derivative[13][13] = {}, schmidt[13][13] = {};
    p[0][0] = schmidt[0][0] = 1.0f;
    const float theta = static_cast<float>(pi / 2.0 - gcLat);
    const float c = static_cast<float>(std::cos(static_cast<double>(theta)));
    const float s = static_cast<float>(std::sin(static_cast<double>(theta)));
    for (int n = 1; n <= 12; ++n) {
        schmidt[n][0] = schmidt[n-1][0] * (2*n-1) / static_cast<float>(n);
        for (int m = 1; m <= n; ++m)
            schmidt[n][m] = schmidt[n][m-1] * static_cast<float>(std::sqrt(static_cast<double>((n-m+1)*(m == 1 ? 2 : 1) / static_cast<float>(n+m))));
        for (int m = 0; m <= n; ++m) {
            if (n == m) {
                p[n][m] = s * p[n-1][m-1];
                derivative[n][m] = c * p[n-1][m-1] + s * derivative[n-1][m-1];
            } else if (n == 1 || m == n-1) {
                p[n][m] = c * p[n-1][m];
                derivative[n][m] = -s * p[n-1][m] + c * derivative[n-1][m];
            } else {
                float k = ((n-1)*(n-1)-m*m) / static_cast<float>((2*n-1)*(2*n-3));
                p[n][m] = c * p[n-1][m] - k * p[n-2][m];
                derivative[n][m] = -s * p[n-1][m] + c * derivative[n-1][m] - k * derivative[n-2][m];
            }
        }
    }
    float powers[15] = {1.0f, reference / radius}, sins[13] = {}, cosines[13] = {1.0f};
    for (int i = 2; i < 15; ++i) powers[i] = powers[i-1] * powers[1];
    sins[1] = static_cast<float>(std::sin(static_cast<double>(gcLon)));
    cosines[1] = static_cast<float>(std::cos(static_cast<double>(gcLon)));
    for (int m = 2; m < 13; ++m) {
        int i = m >> 1;
        sins[m] = sins[m-i] * cosines[i] + cosines[m-i] * sins[i];
        cosines[m] = cosines[m-i] * cosines[i] - sins[m-i] * sins[i];
    }
    const float inverseCos = 1.0f / static_cast<float>(std::cos(static_cast<double>(gcLat)));
    const float years = static_cast<float>(timeMillis - epoch) / (365.0f * 24.0f * 60.0f * 60.0f * 1000.0f);
    float x = 0, y = 0, z = 0;
    for (int n = 1; n < 13; ++n) for (int m = 0; m <= n; ++m) {
        float gg = g[n][m] + years * dg[n][m], hh = h[n][m] + years * dh[n][m];
        x += powers[n+2] * (gg*cosines[m] + hh*sins[m]) * derivative[n][m] * schmidt[n][m];
        y += powers[n+2] * m * (gg*sins[m] - hh*cosines[m]) * p[n][m] * schmidt[n][m] * inverseCos;
        z -= (n+1) * powers[n+2] * (gg*cosines[m] + hh*sins[m]) * p[n][m] * schmidt[n][m];
    }
    const double difference = latRad - gcLat;
    return {static_cast<float>(x * std::cos(difference) + z * std::sin(difference)), y,
            static_cast<float>(-x * std::sin(difference) + z * std::cos(difference))};
}
