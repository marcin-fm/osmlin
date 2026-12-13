#pragma once

#include <QTranslator>

class FrenchPluginTokens final : public QTranslator
{
public:
    QString translate(const char *context, const char *source, const char *, int) const override
    {
        if (QByteArray(context) != "PluginPoiTokens")
            return {};
        if (QByteArray(source) == "Open now")
            return QStringLiteral("Ouvert");
        if (QByteArray(source) == "Open 24/7")
            return QStringLiteral("Ouvert 24/7");
        return {};
    }

    bool isEmpty() const override { return false; }
};
