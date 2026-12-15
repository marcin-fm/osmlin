#pragma once

#include <QString>

class MapStyles;

struct MapAppearance {
    QString style = QStringLiteral("default");
    int magnifier = 100;
    int textScale = 100;

    bool operator==(const MapAppearance &other) const;
};

class MapAppearancePreferences {
public:
    enum class Result { Invalid, Unchanged, Changed };

    const MapAppearance &committed() const { return m_committed; }
    const MapAppearance &effective() const { return m_previewing ? m_preview : m_committed; }
    Result set(const MapStyles &styles, const QString &style, int magnifier, int textScale);
    bool preview(const MapStyles &styles, const QString &style, int magnifier, int textScale);
    bool endPreview();

private:
    MapAppearance m_committed;
    MapAppearance m_preview;
    bool m_previewing = false;
};
