#include <OsmAndCore/QtExtensions.h>

#include "WeatherTest.h"
#include "map/MapView.h"
#include "weather/WeatherForecast.h"

#include <QSettings>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QtTest>

void WeatherTest::observesWeatherPointerLifetime()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("weather.ini")), QSettings::IniFormat);
    MapView view;
    QSignalSpy changed(&view, &MapView::weatherChanged);
    QVERIFY(changed.isValid());

    {
        WeatherForecast replacement(settings);
        {
            WeatherForecast original(settings);
            view.setWeather(&original);
            QCOMPARE(view.weather(), &original);
            QCOMPARE(changed.count(), 1);

            view.setWeather(&original);
            QCOMPARE(view.weather(), &original);
            QCOMPARE(changed.count(), 1);

            view.setWeather(&replacement);
            QCOMPARE(view.weather(), &replacement);
            QCOMPARE(changed.count(), 2);
        }

        QCOMPARE(view.weather(), &replacement);
        QCOMPARE(changed.count(), 2);
    }

    QCOMPARE(view.weather(), nullptr);
    QCOMPARE(changed.count(), 3);
}
