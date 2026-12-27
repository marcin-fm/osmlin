#include "CloudSyncBaseline.h"

#include <QCryptographicHash>
#include <QDataStream>
#include <QSettings>
#include <QVariant>
#include <QXmlStreamReader>

#include <utility>

QByteArray CloudSyncBaseline::contentHash(const QString &type, const QByteArray &payload, const QByteArray &info)
{
    QByteArray data = payload;
    if (type == u"FAVOURITES") {
        QXmlStreamReader xml(payload);
        QByteArray canonical;
        QDataStream stream(&canonical, QIODevice::WriteOnly);
        stream.setVersion(QDataStream::Qt_6_0);
        while (!xml.atEnd()) {
            const auto token = xml.readNext();
            stream << quint32(token);
            switch (token) {
            case QXmlStreamReader::StartElement: {
                stream << xml.qualifiedName().toString() << xml.namespaceUri().toString();
                QStringList attributes;
                for (const auto &attribute : xml.attributes()) {
                    QByteArray encoded;
                    QDataStream entry(&encoded, QIODevice::WriteOnly);
                    entry.setVersion(QDataStream::Qt_6_0);
                    entry << attribute.qualifiedName().toString() << attribute.namespaceUri().toString()
                          << attribute.value().toString();
                    attributes.append(QString::fromLatin1(encoded.toHex()));
                }
                for (const auto &declaration : xml.namespaceDeclarations()) {
                    QByteArray encoded;
                    QDataStream entry(&encoded, QIODevice::WriteOnly);
                    entry.setVersion(QDataStream::Qt_6_0);
                    entry << declaration.prefix().toString() << declaration.namespaceUri().toString();
                    attributes.append(QStringLiteral("namespace:") + QString::fromLatin1(encoded.toHex()));
                }
                attributes.sort();
                stream << attributes;
                break;
            }
            case QXmlStreamReader::EndElement:
                stream << xml.qualifiedName().toString() << xml.namespaceUri().toString();
                break;
            case QXmlStreamReader::Characters:
                stream << xml.text().toString() << xml.isCDATA();
                break;
            case QXmlStreamReader::Comment:
            case QXmlStreamReader::DTD:
            case QXmlStreamReader::EntityReference:
                stream << xml.name().toString() << xml.text().toString();
                break;
            case QXmlStreamReader::ProcessingInstruction:
                stream << xml.processingInstructionTarget().toString() << xml.processingInstructionData().toString();
                break;
            default:
                break;
            }
        }
        if (!xml.hasError() && stream.status() == QDataStream::Ok)
            data = canonical;
    }
    return QCryptographicHash::hash(data + '\0' + info, QCryptographicHash::Sha256).toHex();
}

QString CloudSyncBaseline::itemKey(const QString &accountKey, const QString &type, const QString &name)
{
    const auto identity = (type + QChar(0) + name).toUtf8();
    return accountKey + QStringLiteral("/items/")
        + QString::fromLatin1(QCryptographicHash::hash(identity, QCryptographicHash::Sha256).toHex());
}

bool CloudSyncBaseline::remoteChanged(const QSettings &settings, const QString &key, qint64 remoteVersion,
                                      qint64 infoVersion, bool ambiguousFavorite, const QString &localKey)
{
    const auto knownRemote = settings.value(key + QStringLiteral("/remote"), 0).toLongLong();
    const auto knownInfo = settings.value(key + QStringLiteral("/info"), 0).toLongLong();
    const bool differentOwner = ambiguousFavorite && remoteVersion
        && (!settings.contains(key + QStringLiteral("/localKey"))
            || settings.value(key + QStringLiteral("/localKey")).toString() != localKey);
    return remoteVersion != knownRemote || infoVersion != knownInfo || differentOwner;
}

bool CloudSyncBaseline::uploadPending(const QSettings &settings, const QString &key)
{
    return settings.value(key + QStringLiteral("/pending"), false).toBool();
}

bool CloudSyncBaseline::shouldSkipUpload(const QSettings &settings, const QString &key, const QByteArray &hash,
                                         bool pending, bool resolving)
{
    return !pending && !resolving && settings.value(key + QStringLiteral("/hash")).toByteArray() == hash;
}

bool CloudSyncBaseline::beginUpload(QSettings &settings, const QString &key)
{
    settings.setValue(key + QStringLiteral("/pending"), true);
    settings.sync();
    return settings.status() == QSettings::NoError;
}

bool CloudSyncBaseline::saveConfirmed(QSettings &settings, const QString &key, const QByteArray &hash,
                                      qint64 remoteVersion, qint64 infoVersion, bool favorite,
                                      const QString &localKey)
{
    const auto priorHash = settings.value(key + "/hash");
    const auto priorRemote = settings.value(key + "/remote");
    const auto priorInfo = settings.value(key + "/info");
    const auto priorLocalKey = settings.value(key + "/localKey");
    settings.remove(key + "/pending");
    settings.setValue(key + "/hash", hash);
    settings.setValue(key + "/remote", remoteVersion);
    settings.setValue(key + "/info", infoVersion);
    if (favorite)
        settings.setValue(key + "/localKey", localKey);
    settings.sync();
    if (settings.status() == QSettings::NoError)
        return true;

    // QSettings retains failed writes in its process-wide cache.
    // Preserve the uncertain upload and the old baseline there as
    // well as in the previously persisted journal.
    settings.setValue(key + "/pending", true);
    for (const auto &entry : {qMakePair(QStringLiteral("/hash"), priorHash),
                              qMakePair(QStringLiteral("/remote"), priorRemote),
                              qMakePair(QStringLiteral("/info"), priorInfo),
                              qMakePair(QStringLiteral("/localKey"), priorLocalKey)}) {
        if (entry.second.isValid())
            settings.setValue(key + entry.first, entry.second);
        else
            settings.remove(key + entry.first);
    }
    return false;
}
