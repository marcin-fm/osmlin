#pragma once

#include <QObject>

class PluginFilterTest final : public QObject
{
    Q_OBJECT

private slots:
    void parsesLocalizedTokens_data();
    void parsesLocalizedTokens();
    void parsesItalianLocaleSwitchFallback();
    void parsesTranslatedTokens();
    void parsesSeveralFiltersInOneLocale();
    void parsesPoiFilterAttributesAndTextFallback();
    void parsesAdditionalNameAndDuplicateFilterCases();
};
