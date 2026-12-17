#pragma once

#include "mapview/TestSupport.h"

#include <QDataStream>
#include <QFile>
#include <QPointingDevice>
#include <QQuickWindow>
#include <QtTest>

namespace MediaTestSupport {
using namespace MapViewTestSupport;

inline bool writeFixture(const QString &path, const QByteArray &contents)
{
    QFile file(path);
    return file.open(QIODevice::WriteOnly) && file.write(contents) == contents.size() && file.flush();
}

inline bool writeWaveFixture(const QString &path, quint32 milliseconds)
{
    QFile wave(path);
    if (!wave.open(QIODevice::WriteOnly))
        return false;
    const quint32 dataSize = 16 * milliseconds;
    QDataStream out(&wave);
    out.setByteOrder(QDataStream::LittleEndian);
    out.writeRawData("RIFF", 4);
    out << quint32(36 + dataSize);
    out.writeRawData("WAVEfmt ", 8);
    out << quint32(16) << quint16(1) << quint16(1) << quint32(8000)
        << quint32(16000) << quint16(2) << quint16(16);
    out.writeRawData("data", 4);
    out << dataSize;
    return out.status() == QDataStream::Ok && wave.flush() && wave.resize(44 + dataSize);
}

inline QQuickItem *mediaItem(QQuickWindow *window, const char *name)
{
    return sceneItem(window->contentItem(), QString::fromLatin1(name));
}

inline bool tapMediaControl(QQuickWindow *window, QPointingDevice *touch, QQuickItem *control, bool reveal = false)
{
    if (!control || !control->isVisible())
        return false;
    if (reveal)
        revealControl(control);
    const auto point = sceneCenter(control);
    QTest::touchEvent(window, touch).press(0, point, window);
    QTest::touchEvent(window, touch).release(0, point, window);
    return true;
}

inline bool tapMediaItem(QQuickWindow *window, QPointingDevice *touch, const char *name)
{
    return tapMediaControl(window, touch, mediaItem(window, name), true);
}

}
