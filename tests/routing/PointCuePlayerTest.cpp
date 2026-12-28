#include "routing/announcements/PointCuePlayer.h"

#include <QPointer>
#include <QVector>
#include <QtTest>

#include <memory>

namespace {

struct RecordingFactory
{
    QObject *operator()(QObject *parent)
    {
        ++calls;
        if (fail)
            return nullptr;
        auto *stream = new QObject(parent);
        created.append(stream);
        return stream;
    }

    QVector<QPointer<QObject>> created;
    int calls = 0;
    bool fail = false;
};

} // namespace

class PointCuePlayerTest final : public QObject
{
    Q_OBJECT

private slots:
    void managesPointCueStreams();
    void ignoresMutedAndUnavailablePlayback();
    void cleansStreamsAndRecoversFromFactoryFailure();
};

void PointCuePlayerTest::managesPointCueStreams()
{
    RecordingFactory factory;
    auto owner = std::make_unique<PointCuePlayer>(
        [&factory](QObject *parent) { return factory(parent); });

    for (int i = 0; i < 5; ++i)
        owner->play(false, true);
    QCOMPARE(factory.created.size(), 5);
    for (const auto &stream : factory.created)
        QVERIFY(stream);

    owner->play(false, true);
    QCOMPARE(factory.created.size(), 6);
    QVERIFY(factory.created.at(0).isNull());
    for (int i = 1; i < factory.created.size(); ++i)
        QVERIFY(factory.created.at(i));

    owner.reset();
    QCOMPARE(factory.created.size(), 6);
    for (const auto &stream : factory.created)
        QVERIFY(stream.isNull());
}

void PointCuePlayerTest::ignoresMutedAndUnavailablePlayback()
{
    RecordingFactory factory;
    PointCuePlayer owner([&factory](QObject *parent) { return factory(parent); });

    for (int i = 0; i < 5; ++i)
        owner.play(false, true);
    QCOMPARE(factory.created.size(), 5);
    QCOMPARE(factory.calls, 5);
    for (const auto &stream : factory.created)
        QVERIFY(stream);

    owner.play(true, true);
    owner.play(false, false);
    QCOMPARE(factory.calls, 5);
    QCOMPARE(factory.created.size(), 5);
    for (const auto &stream : factory.created)
        QVERIFY(stream); // Muting or losing the provider does not stop a cue.

    owner.play(false, true);
    QCOMPARE(factory.calls, 6);
    QCOMPARE(factory.created.size(), 6);
}

void PointCuePlayerTest::cleansStreamsAndRecoversFromFactoryFailure()
{
    RecordingFactory factory;
    auto owner = std::make_unique<PointCuePlayer>(
        [&factory](QObject *parent) { return factory(parent); });

    for (int i = 0; i < 5; ++i)
        owner->play(false, true);
    QCOMPARE(factory.created.size(), 5);
    QCOMPARE(factory.calls, 5);
    for (const auto &stream : factory.created)
        QVERIFY(stream);

    delete factory.created.at(2).data(); // Completion or backend error.
    QVERIFY(factory.created.at(2).isNull());

    factory.fail = true;
    owner->play(false, true);
    QCOMPARE(factory.calls, 6);
    QCOMPARE(factory.created.size(), 5);

    factory.fail = false;
    owner->play(false, true);
    QCOMPARE(factory.calls, 7);
    QCOMPARE(factory.created.size(), 6);
    QVERIFY(factory.created.at(5));

    owner->stop();
    QCOMPARE(factory.created.size(), 6);
    for (const auto &stream : factory.created)
        QVERIFY(stream.isNull());

    owner->play(false, true);
    QCOMPARE(factory.calls, 8);
    QCOMPARE(factory.created.size(), 7);
    QVERIFY(factory.created.at(6));
    owner.reset();
    QCOMPARE(factory.created.size(), 7);
    QVERIFY(factory.created.at(6).isNull());
}

QTEST_GUILESS_MAIN(PointCuePlayerTest)
#include "PointCuePlayerTest.moc"
