#pragma once

#include <QNetworkInformation>

namespace NetworkConnection {
inline bool connectedByWifi()
{
    using Network = QNetworkInformation;
    if (!Network::instance())
        Network::loadBackendByFeatures(Network::Feature::TransportMedium);
    const auto *network = Network::instance();
    return network && network->transportMedium() == Network::TransportMedium::WiFi
        && network->reachability() != Network::Reachability::Disconnected;
}
}
