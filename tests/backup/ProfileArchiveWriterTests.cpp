#include "ProfileArchiveTest.h"
#include "backup/OsfArchive.h"
#include "../fixtures/MapDownloadFixtures.h"

#include <QBuffer>
#include <QFile>
#include <QSaveFile>
#include <QTemporaryDir>
#include <QtTest>

#include <algorithm>
#include <utility>

namespace {
class ArchiveInput : public QIODevice
{
public:
    ArchiveInput(QByteArray bytes, qint64 advertised, bool sequential = false)
        : m_bytes(std::move(bytes)), m_advertised(advertised), m_sequential(sequential)
    {
        open(QIODevice::ReadOnly | QIODevice::Unbuffered);
    }
    qint64 size() const override { return m_advertised; }
    bool isSequential() const override { return m_sequential; }
protected:
    qint64 readData(char *data, qint64 maxSize) override
    {
        const auto count = std::min({maxSize, qint64(3), qint64(m_bytes.size()) - m_offset});
        if (count > 0) {
            std::copy_n(m_bytes.constData() + m_offset, count, data);
            m_offset += count;
        }
        return count;
    }
    qint64 writeData(const char *, qint64) override { return -1; }
private:
    QByteArray m_bytes;
    qint64 m_advertised;
    qint64 m_offset = 0;
    bool m_sequential;
};

class ChangingArchiveFile : public QFile
{
public:
    ChangingArchiveFile(const QString &path, bool grow) : QFile(path), m_grow(grow) {}
    bool changed() const { return m_changed; }
protected:
    qint64 readData(char *data, qint64 maxSize) override
    {
        const auto count = QFile::readData(data, std::min(maxSize, qint64(3)));
        if (count > 0 && !m_attempted) {
            m_attempted = true;
            QFile other(fileName());
            if (other.open(QIODevice::ReadWrite)) {
                if (m_grow)
                    m_changed = other.seek(other.size()) && other.write("ghi", 3) == 3 && other.flush();
                else
                    m_changed = other.resize(3);
            }
        }
        return count;
    }
private:
    bool m_grow;
    bool m_attempted = false;
    bool m_changed = false;
};

}

namespace {
// A read error after the advertised bytes is not a clean EOF.
class FailedEofInput final : public ArchiveInput
{
public:
    using ArchiveInput::ArchiveInput;
    bool failed = false;
protected:
    qint64 readData(char *data, qint64 maxSize) override
    {
        const auto count = ArchiveInput::readData(data, maxSize);
        if (count != 0 || maxSize == 0)
            return count;
        failed = true;
        return -1;
    }
};

bool commitArchiveEntry(const QString &path, QIODevice &input)
{
    QSaveFile output(path);
    if (!output.open(QIODevice::WriteOnly))
        return false;
    auto writer = OsfArchive::openZipWriter(output);
    return writer && OsfArchive::writeEntry(writer.get(), QStringLiteral("entry"), input)
        && archive_write_close(writer.get()) == ARCHIVE_OK && output.commit();
}

void checkValidEntries(const QString &path)
{
    ArchiveInput normalInput("abcdef", 6);
    QVERIFY(commitArchiveEntry(path, normalInput));
    auto reader = OsfArchive::openZip(path);
    QVERIFY(reader);
    archive_entry *header = nullptr;
    QCOMPARE(archive_read_next_header(reader.get(), &header), ARCHIVE_OK);
    QByteArray actual;
    QBuffer extracted(&actual);
    QVERIFY(extracted.open(QIODevice::WriteOnly));
    QVERIFY(OsfArchive::extract(reader.get(), extracted, 1024));
    QCOMPARE(actual, QByteArrayLiteral("abcdef"));
    QCOMPARE(archive_read_next_header(reader.get(), &header), ARCHIVE_EOF);
    ArchiveInput emptyInput({}, 0);
    QVERIFY(commitArchiveEntry(path, emptyInput));
    reader = OsfArchive::openZip(path);
    QVERIFY(reader);
    QCOMPARE(archive_read_next_header(reader.get(), &header), ARCHIVE_OK);
    QCOMPARE(archive_entry_size(header), qint64(0));
    actual.clear();
    QVERIFY(OsfArchive::extract(reader.get(), extracted, 1024));
    QVERIFY(actual.isEmpty());
    QCOMPARE(archive_read_next_header(reader.get(), &header), ARCHIVE_EOF);
}
}

void ProfileArchiveTest::rejectsShortArchiveEntries()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto path = directory.filePath(QStringLiteral("backup.osf"));
    const auto original = QByteArrayLiteral("old backup");
    const auto verifyPreserved = [&] {
        QFile file(path);
        QVERIFY(file.open(QIODevice::ReadOnly));
        QCOMPARE(file.readAll(), original);
    };
    {
        QFile file(path);
        QVERIFY(file.open(QIODevice::WriteOnly));
        QCOMPARE(file.write(original), qint64(original.size()));
    }
    ArchiveInput shortInput("abc", 6);
    QVERIFY(!commitArchiveEntry(path, shortInput));
    verifyPreserved();
    if (QTest::currentTestFailed())
        return;
    FailedEofInput failedEof("abcdef", 6);
    QVERIFY(!commitArchiveEntry(path, failedEof));
    QVERIFY(failedEof.failed);
    QCOMPARE(failedEof.pos(), qint64(6));
    verifyPreserved();
    if (QTest::currentTestFailed())
        return;
    ArchiveInput excessInput("abcdef", 3);
    QVERIFY(!commitArchiveEntry(path, excessInput));
    verifyPreserved();
    if (QTest::currentTestFailed())
        return;
    ArchiveInput sequentialInput("abc", 3, true);
    QVERIFY(!commitArchiveEntry(path, sequentialInput));
    verifyPreserved();
    if (QTest::currentTestFailed())
        return;
    ArchiveInput unknownInput("abc", -1);
    QVERIFY(!commitArchiveEntry(path, unknownInput));
    verifyPreserved();
    if (QTest::currentTestFailed())
        return;
    QBuffer positioned;
    positioned.setData(QByteArrayLiteral("abcdef"));
    QVERIFY(positioned.open(QIODevice::ReadOnly));
    QVERIFY(positioned.seek(2));
    QVERIFY(!commitArchiveEntry(path, positioned));
    QCOMPARE(positioned.pos(), 2);
    verifyPreserved();
    if (QTest::currentTestFailed())
        return;
    checkValidEntries(path);
}

void ProfileArchiveTest::rejectsArchiveFileSizeChanges()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto source = directory.filePath(QStringLiteral("source"));
    const auto destination = directory.filePath(QStringLiteral("backup.osf"));
    const QByteArray original("old backup");
    for (const bool grow : {false, true}) {
        QVERIFY(MapDownloadFixtures::writeFile(source, QByteArrayLiteral("abcdef")));
        QVERIFY(MapDownloadFixtures::writeFile(destination, original));
        ChangingArchiveFile input(source, grow);
        QVERIFY(input.open(QIODevice::ReadOnly | QIODevice::Unbuffered));
        {
            QSaveFile output(destination);
            QVERIFY(output.open(QIODevice::WriteOnly));
            auto writer = OsfArchive::openZipWriter(output);
            QVERIFY(writer);
            QVERIFY(!OsfArchive::writeEntry(writer.get(), QStringLiteral("entry"), input));
            QVERIFY(input.changed());
            QCOMPARE(input.size(), qint64(grow ? 9 : 3));
        }
        QFile saved(destination);
        QVERIFY(saved.open(QIODevice::ReadOnly));
        QCOMPARE(saved.readAll(), original);
    }
}
