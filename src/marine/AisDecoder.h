#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <unordered_map>

// One decoded update; absent fields must not overwrite previously received data.
struct AisUpdate {
    int type = 0;
    std::uint32_t mmsi = 0;
    std::optional<double> latitude, longitude, speedKnots, courseDegrees;
    std::optional<int> headingDegrees;
    std::optional<std::string> name;
};

class AisDecoder {
public:
    // Returns an update only for a complete, supported, valid VDM sentence.
    std::optional<AisUpdate> receive(const std::string &sentence);

private:
    struct Partial {
        int total = 0;
        int next = 0;
        std::string payload;
        std::uint64_t age = 0;
    };
    std::unordered_map<std::string, Partial> partials;
    std::uint64_t sequence = 0;
};
