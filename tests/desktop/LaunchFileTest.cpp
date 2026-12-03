#include "desktop/LaunchFile.h"

#include <QtTest>

class LaunchFileTest : public QObject
{
    Q_OBJECT
private slots:
    void localPaths()
    {
        QCOMPARE(launchLocalFile(QStringLiteral("/tmp/a b.gpx")).toLocalFile(), QStringLiteral("/tmp/a b.gpx"));
        QCOMPARE(launchLocalFile(QStringLiteral("file:///tmp/a%20b.gpx")).toLocalFile(), QStringLiteral("/tmp/a b.gpx"));
        QVERIFY(launchLocalFile(QStringLiteral("relative.obf")).isLocalFile());
    }
    void remoteUrls()
    {
        QVERIFY(launchLocalFile(QStringLiteral("https://example.org/a.gpx")).isEmpty());
        QVERIFY(launchLocalFile(QStringLiteral("file://remote.example/a.gpx")).isEmpty());
        QVERIFY(launchLocalFile(QStringLiteral("content://provider/a.gpx")).isEmpty());
    }
};

QTEST_APPLESS_MAIN(LaunchFileTest)
#include "LaunchFileTest.moc"
