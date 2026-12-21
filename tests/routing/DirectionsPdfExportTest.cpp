#include "routing/presentation/DirectionsPdfExport.h"

#include <QFile>
#include <QGuiApplication>
#include <QProcess>
#include <QTemporaryDir>
#include <QUrl>
#include <QtTest>

#ifdef Q_OS_UNIX
#include <csignal>
#include <cstdlib>
#include <sys/resource.h>
#endif

namespace {
QVariantList directions()
{
    return {QVariantMap{{QStringLiteral("instruction"), QStringLiteral("Turn <left> & \"go\"")},
                        {QStringLiteral("description"), QStringLiteral("A & B > C")}}};
}

#ifdef Q_OS_UNIX
int failedWriteWorker(const QString &path)
{
    bool injected = false;
    const bool saved = DirectionsPdfExport::save(QUrl::fromLocalFile(path), directions(), [] { return false; }, [&] {
        struct sigaction action {};
        action.sa_handler = SIG_IGN;
        sigemptyset(&action.sa_mask);
        struct rlimit restricted {};
        if (getrlimit(RLIMIT_FSIZE, &restricted) != 0 || sigaction(SIGXFSZ, &action, nullptr) != 0)
            return QStringLiteral("summary");
        restricted.rlim_cur = 0;
        struct rlimit actual {};
        injected = setrlimit(RLIMIT_FSIZE, &restricted) == 0
            && getrlimit(RLIMIT_FSIZE, &actual) == 0 && actual.rlim_cur == 0;
        return QStringLiteral("summary");
    });
    if (!injected)
        return 2;
    return saved ? 3 : 0;
}
#endif
}

class DirectionsPdfExportTest : public QObject
{
    Q_OBJECT
private slots:
    void escapesDocument();
    void rejectsInvalidInputsBeforeSummary();
    void writesPdfAndEvaluatesSummaryAfterOpen();
#ifdef Q_OS_UNIX
    void failedWritePreservesExistingFile();
#endif
};

void DirectionsPdfExportTest::escapesDocument()
{
    QCOMPARE(DirectionsPdfExport::html(QStringLiteral("A <route>"), QStringLiteral("\"one\" & two"), directions()),
             QStringLiteral("<h1>A &lt;route&gt;</h1><p>&quot;one&quot; &amp; two</p><ol>"
                            "<li><p><strong>Turn &lt;left&gt; &amp; &quot;go&quot;</strong><br>"
                            "A &amp; B &gt; C</p></li></ol>"));
}

void DirectionsPdfExportTest::rejectsInvalidInputsBeforeSummary()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    int transitCalls = 0;
    int summaryCalls = 0;
    const auto transit = [&] { ++transitCalls; return false; };
    const auto summary = [&] { ++summaryCalls; return QStringLiteral("summary"); };
    QVERIFY(!DirectionsPdfExport::save(QUrl(QStringLiteral("https://example.invalid/a.pdf")),
                                       directions(), transit, summary));
    QCOMPARE(transitCalls, 0);
    const auto file = QUrl::fromLocalFile(directory.filePath(QStringLiteral("a.pdf")));
    QVERIFY(!DirectionsPdfExport::save(file, {}, transit, summary));
    QCOMPARE(transitCalls, 1);
    QVERIFY(!DirectionsPdfExport::save(file, directions(), [] { return true; }, summary));
    QVERIFY(!DirectionsPdfExport::save(QUrl::fromLocalFile(directory.path()), directions(), transit, summary));
    QCOMPARE(transitCalls, 2);
    QCOMPARE(summaryCalls, 0);
    QVERIFY(!QFile::exists(file.toLocalFile()));
}

void DirectionsPdfExportTest::writesPdfAndEvaluatesSummaryAfterOpen()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto path = directory.filePath(QStringLiteral("directions.pdf"));
    QFile file(path);
    QVERIFY(file.open(QIODevice::WriteOnly));
    QCOMPARE(file.write("original"), qint64(8));
    file.close();
    int summaryCalls = 0;
    bool originalStillPresent = false;
    const auto summary = [&] {
        ++summaryCalls;
        QFile original(path);
        originalStillPresent = original.open(QIODevice::ReadOnly) && original.readAll() == "original";
        return QStringLiteral("Summary <one>");
    };
    QVERIFY(DirectionsPdfExport::save(QUrl::fromLocalFile(path), directions(), [] { return false; }, summary));
    QCOMPARE(summaryCalls, 1);
    QVERIFY(originalStillPresent);
    QVERIFY(file.open(QIODevice::ReadOnly));
    const auto pdf = file.readAll();
    QVERIFY(pdf.startsWith("%PDF-"));
    QVERIFY(pdf.trimmed().endsWith("%%EOF"));
}

#ifdef Q_OS_UNIX
void DirectionsPdfExportTest::failedWritePreservesExistingFile()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto path = directory.filePath(QStringLiteral("directions.pdf"));
    QFile file(path);
    QVERIFY(file.open(QIODevice::WriteOnly));
    QCOMPARE(file.write("original"), qint64(8));
    file.close();
    QProcess child;
    child.start(QCoreApplication::applicationFilePath(),
                {QStringLiteral("--failed-write-worker"), path});
    QVERIFY(child.waitForStarted(5000));
    QVERIFY(child.waitForFinished(30000));
    QCOMPARE(child.exitStatus(), QProcess::NormalExit);
    QCOMPARE(child.exitCode(), 0);
    QVERIFY(file.open(QIODevice::ReadOnly));
    QCOMPARE(file.readAll(), QByteArray("original"));
}
#endif

int main(int argc, char **argv)
{
    QGuiApplication app(argc, argv);
#ifdef Q_OS_UNIX
    if (argc == 3 && QByteArray(argv[1]) == "--failed-write-worker") {
        const int result = failedWriteWorker(QString::fromLocal8Bit(argv[2]));
        // The size limit and signal disposition belong only to this short-lived process.
        std::_Exit(result);
    }
#endif
    DirectionsPdfExportTest test;
    return QTest::qExec(&test, argc, argv);
}
#include "DirectionsPdfExportTest.moc"
