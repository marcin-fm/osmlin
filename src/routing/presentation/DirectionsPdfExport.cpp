#include "DirectionsPdfExport.h"

#include <QCoreApplication>
#include <QPdfWriter>
#include <QSaveFile>
#include <QTextDocument>
#include <QUrl>

QString DirectionsPdfExport::html(const QString &title, const QString &summary, const QVariantList &directions)
{
    QString result = QStringLiteral("<h1>%1</h1><p>%2</p><ol>")
        .arg(title.toHtmlEscaped(), summary.toHtmlEscaped());
    for (const auto &direction : directions) {
        const auto step = direction.toMap();
        result += QStringLiteral("<li><p><strong>%1</strong><br>%2</p></li>")
            .arg(step.value(QStringLiteral("instruction")).toString().toHtmlEscaped(),
                 step.value(QStringLiteral("description")).toString().toHtmlEscaped());
    }
    return result + QStringLiteral("</ol>");
}

bool DirectionsPdfExport::save(const QUrl &file, const QVariantList &directions,
                               const std::function<bool()> &publicTransport,
                               const std::function<QString()> &summary)
{
    if (!file.isLocalFile() || publicTransport() || directions.isEmpty())
        return false;

    QSaveFile output(file.toLocalFile());
    if (!output.open(QIODevice::WriteOnly))
        return false;

    const auto title = QCoreApplication::translate("RoutePlanner", "Route directions");
    const auto documentHtml = html(title, summary(), directions);
    {
        QPdfWriter pdf(&output);
        pdf.setTitle(title);
        pdf.setCreator(QStringLiteral("osmlin"));
        QTextDocument document;
        document.setHtml(documentHtml);
        document.print(&pdf);
    }
    return output.error() == QFileDevice::NoError && output.size() > 0 && output.commit();
}
