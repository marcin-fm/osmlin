#pragma once

#include <QNetworkInformation>

namespace NetworkConnection {
inline const QNetworkInformation *information()
{
    using Network = QNetworkInformation;
    if (!Network::instance()
        && !Network::loadBackendByFeatures(Network::Feature::TransportMedium | Network::Feature::Metered)
        && !Network::loadBackendByFeatures(Network::Feature::TransportMedium))
        Network::loadBackendByFeatures(Network::Feature::Metered);
    return Network::instance();
}

inline bool connectedByWifi()
{
    using Network = QNetworkInformation;
    const auto *network = information();
    return network && network->transportMedium() == Network::TransportMedium::WiFi
        && network->reachability() != Network::Reachability::Disconnected;
}

inline bool meteredOrCellular()
{
    const auto *network = information();
    return network && (network->isMetered()
        || network->transportMedium() == QNetworkInformation::TransportMedium::Cellular);
}
}
