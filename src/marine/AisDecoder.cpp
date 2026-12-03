#include "AisDecoder.h"

#include <algorithm>
#include <cmath>
#include <vector>

namespace {
int hex(char c)
{
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    return -1;
}

std::vector<std::string> split(const std::string &s)
{
    std::vector<std::string> fields;
    std::size_t start = 0;
    for (std::size_t i = 0; i <= s.size(); ++i)
        if (i == s.size() || s[i] == ',') {
            fields.push_back(s.substr(start, i - start));
            start = i + 1;
        }
    return fields;
}

struct Bits {
    std::vector<int> data;
    unsigned get(int offset, int width) const {
        unsigned value = 0;
        for (int i = 0; i < width; ++i) value = (value << 1) | data[offset + i];
        return value;
    }
    int signedValue(int offset, int width) const {
        unsigned value = get(offset, width);
        return (value & (1u << (width - 1))) ? int(value) - int(1u << width) : int(value);
    }
    std::string text(int offset, int width) const {
        static constexpr char alphabet[] = "@ABCDEFGHIJKLMNOPQRSTUVWXYZ[\\]^_ !\"#$%&'()*+,-./0123456789:;<=>?";
        std::string result;
        for (int i = 0; i < width; i += 6) result += alphabet[get(offset + i, 6)];
        while (!result.empty() && (result.back() == '@' || result.back() == ' ')) result.pop_back();
        return result;
    }
};

std::optional<AisUpdate> decode(const std::string &payload, int fill)
{
    Bits bits;
    for (unsigned char c : payload) {
        if (!((c >= '0' && c <= 'W') || (c >= '`' && c <= 'w'))) return {};
        int v = c - 48;
        if (v > 40) v -= 8;
        for (int i = 5; i >= 0; --i) bits.data.push_back((v >> i) & 1);
    }
    if (bits.data.size() < std::size_t(fill + 38)) return {};
    for (int i = 0; i < fill; ++i)
        if (bits.data[bits.data.size() - 1 - i]) return {};
    bits.data.resize(bits.data.size() - fill);
    AisUpdate result;
    result.type = bits.get(0, 6);
    result.mmsi = bits.get(8, 30);
    if (!result.mmsi || result.mmsi > 999999999) return {};
    const int type = result.type;
    const auto size = bits.data.size();
    if (type >= 1 && type <= 3 ? size != 168 : type == 18 ? size != 168 :
        type == 19 ? size != 312 : type == 5 ? size != 424 :
        type == 24 ? (size != 160 && size != 168) : true) return {};
    if (type == 24) {
        if (bits.get(38, 2) != 0) return {};
        result.name = bits.text(40, 120);
        return result;
    }
    if (type == 5) {
        result.name = bits.text(112, 120);
        return result;
    }
    const bool classA = type <= 3;
    const int lonOffset = classA ? 61 : 57;
    const int latOffset = classA ? 89 : 85;
    const int lon = bits.signedValue(lonOffset, 28);
    const int lat = bits.signedValue(latOffset, 27);
    if (std::abs(lon) <= 180 * 600000) result.longitude = lon / 600000.0;
    if (std::abs(lat) <= 90 * 600000) result.latitude = lat / 600000.0;
    const unsigned speed = bits.get(classA ? 50 : 46, 10);
    const unsigned course = bits.get(classA ? 116 : 112, 12);
    const unsigned heading = bits.get(classA ? 128 : 124, 9);
    if (speed < 1023) result.speedKnots = speed / 10.0;
    if (course < 3600) result.courseDegrees = course / 10.0;
    if (heading < 360) result.headingDegrees = int(heading);
    if (type == 19) result.name = bits.text(143, 120);
    return result;
}
}

std::optional<AisUpdate> AisDecoder::receive(const std::string &input)
{
    ++sequence;
    // Age by received sentences, not wall time, so state remains bounded even offline.
    for (auto it = partials.begin(); it != partials.end();) {
        if (sequence - it->second.age > 128) it = partials.erase(it);
        else ++it;
    }
    std::string s = input;
    if (!s.empty() && s.back() == '\n') s.pop_back();
    if (!s.empty() && s.back() == '\r') s.pop_back();
    if (s.size() < 10 || s.size() > 82 || s[0] != '!') return {};
    const auto star = s.find('*');
    if (star == std::string::npos || star + 3 != s.size()) return {};
    const int high = hex(s[star + 1]), low = hex(s[star + 2]);
    if (high < 0 || low < 0) return {};
    unsigned checksum = 0;
    for (std::size_t i = 1; i < star; ++i) checksum ^= static_cast<unsigned char>(s[i]);
    if (checksum != unsigned(high * 16 + low)) return {};
    const auto f = split(s.substr(1, star - 1));
    if (f.size() != 7 || f[0].size() != 5 || f[0].substr(2) != "VDM" ||
        f[0][0] < 'A' || f[0][0] > 'Z' || f[0][1] < 'A' || f[0][1] > 'Z' ||
        f[1].size() != 1 || f[1][0] < '1' || f[1][0] > '9' ||
        f[2].size() != 1 || f[2][0] < '1' || f[2][0] > f[1][0] ||
        f[3].size() > 1 || (!f[3].empty() && (f[3][0] < '0' || f[3][0] > '9')) ||
        (f[4] != "" && f[4] != "A" && f[4] != "B" && f[4] != "1" && f[4] != "2") ||
        f[5].empty() || f[6].size() != 1 || f[6][0] < '0' || f[6][0] > '5') return {};
    for (unsigned char c : f[5])
        if (!((c >= '0' && c <= 'W') || (c >= '`' && c <= 'w'))) return {};
    const int total = f[1][0] - '0', number = f[2][0] - '0', fill = f[6][0] - '0';
    if (number != total && fill != 0) return {};
    if (total == 1) return decode(f[5], fill);
    const std::string key = f[0] + ":" + f[3] + ":" + f[4];
    if (number == 1) {
        if (partials.size() >= 32 && !partials.count(key)) {
            auto oldest = std::min_element(partials.begin(), partials.end(),
                [](const auto &a, const auto &b) { return a.second.age < b.second.age; });
            partials.erase(oldest);
        }
        partials[key] = {total, 2, f[5], sequence};
        return {};
    }
    auto it = partials.find(key);
    if (it == partials.end()) return {};
    if (it->second.total != total || it->second.next != number ||
        it->second.payload.size() + f[5].size() > 1024) {
        partials.erase(it);
        return {};
    }
    it->second.payload += f[5];
    it->second.next++;
    it->second.age = sequence;
    if (number != total) return {};
    const auto result = decode(it->second.payload, fill);
    partials.erase(it);
    return result;
}
