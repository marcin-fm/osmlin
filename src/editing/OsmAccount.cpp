#include "OsmAccount.h"

#include <QNetworkRequest>
#include <QSet>

#ifdef OSMLIN_OSM_OAUTH
#include <QHostAddress>
#include <QNetworkAccessManager>
#include <QOAuth2AuthorizationCodeFlow>
#include <QOAuthHttpServerReplyHandler>
#endif

#include <algorithm>
#include <utility>

namespace {
const QSet<QByteArray> scopes{"write_notes", "write_api", "write_gpx"};
}

OsmAccount::OsmAccount(QString clientId, QUrl authorize, QUrl token)
    : m_clientId(std::move(clientId)), m_authorizeUrl(std::move(authorize)), m_tokenUrl(std::move(token))
{
    m_timeout.setSingleShot(true);
    connect(&m_timeout, &QTimer::timeout, this, [this] { finish(tr("OpenStreetMap sign-in timed out.")); });
}

bool OsmAccount::available() const
{
#ifdef OSMLIN_OSM_OAUTH
    return !m_clientId.isEmpty();
#else
    return false;
#endif
}

bool OsmAccount::authorize(QNetworkRequest &request, const QByteArray &scope) const
{
    if (!signedIn() || !scopes.contains(scope))
        return false;
    request.setRawHeader("Authorization", "Bearer " + m_token);
    return true;
}

void OsmAccount::signIn()
{
#ifdef OSMLIN_OSM_OAUTH
    if (!available() || signingIn() || signedIn())
        return;

    auto *flow = new QOAuth2AuthorizationCodeFlow(this);
    auto *network = new QNetworkAccessManager(flow);
    network->setRedirectPolicy(QNetworkRequest::ManualRedirectPolicy);
    network->setTransferTimeout(15000);
    flow->setNetworkAccessManager(network);
    flow->setClientIdentifier(m_clientId);
    flow->setAuthorizationUrl(m_authorizeUrl);
    flow->setTokenUrl(m_tokenUrl);
    flow->setRequestedScopeTokens(scopes);
    flow->setPkceMethod(QOAuth2AuthorizationCodeFlow::PkceMethod::S256);

    auto *callback = new QOAuthHttpServerReplyHandler(QHostAddress::LocalHost, 0, flow);
    if (!callback->isListening()) {
        flow->deleteLater();
        finish(tr("Could not open the local sign-in callback."));
        return;
    }
    callback->setCallbackHost(QStringLiteral("127.0.0.1"));
    callback->setCallbackPath(QStringLiteral("/osmlin/oauth"));
    callback->setCallbackText(tr("OpenStreetMap returned to osmlin. You can close this browser tab."));
    flow->setReplyHandler(callback);
    connect(flow, &QAbstractOAuth::authorizeWithBrowser, this, [this](const QUrl &url) {
        m_browserUrl = url;
        emit changed();
    });
    connect(flow, &QAbstractOAuth::granted, this, [this, flow] {
        const auto token = flow->token().toLatin1();
        const bool validToken = !token.isEmpty() && token.size() <= 4096
            && std::all_of(token.cbegin(), token.cend(), [](char ch) { return ch > ' ' && ch < 127; });
        if (!validToken || flow->grantedScopeTokens() != scopes) {
            finish(tr("OpenStreetMap did not grant the requested permission."));
            return;
        }
        m_token = token;
        finish();
    });
    connect(flow, &QAbstractOAuth::requestFailed, this, [this] {
        finish(tr("OpenStreetMap sign-in did not complete."));
    });
    connect(flow, &QAbstractOAuth2::serverReportedErrorOccurred, this, [this] {
        finish(tr("OpenStreetMap declined sign-in."));
    });
    m_attempt = flow;
    m_error.clear();
    m_timeout.start(120000);
    flow->grant();
#endif
}

void OsmAccount::signOut()
{
    m_token.clear();
    finish();
}

void OsmAccount::finish(const QString &error)
{
#ifdef OSMLIN_OSM_OAUTH
    if (auto *flow = std::exchange(m_attempt, nullptr)) {
        disconnect(flow, nullptr, this, nullptr);
        static_cast<QOAuthHttpServerReplyHandler *>(flow->replyHandler())->close();
        flow->deleteLater();
    }
#endif
    m_timeout.stop();
    m_browserUrl.clear();
    m_error = error;
    emit changed();
}
