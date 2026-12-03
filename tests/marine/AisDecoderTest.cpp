#include "marine/AisDecoder.h"

#include <cmath>
#include <cstdlib>
#include <iostream>
#include <string>

namespace {
void check(bool condition, const char *name)
{
    if (!condition) {
        std::cerr << "FAILED: " << name << '\n';
        std::exit(1);
    }
}

void put(std::string &bits, int offset, int width, unsigned value)
{
    for (int i = 0; i < width; ++i)
        bits[offset + i] = ((value >> (width - i - 1)) & 1) ? '1' : '0';
}

void name(std::string &bits, int offset, const std::string &text)
{
    const std::string chars = "@ABCDEFGHIJKLMNOPQRSTUVWXYZ[\\]^_ !\"#$%&'()*+,-./0123456789:;<=>?";
    for (int i = 0; i < 20; ++i)
        put(bits, offset + i * 6, 6, i < int(text.size()) ? chars.find(text[i]) : 0);
}

std::string payload(std::string bits, int &fill)
{
    fill = (6 - bits.size() % 6) % 6;
    bits.append(fill, '0');
    std::string out;
    for (std::size_t i = 0; i < bits.size(); i += 6) {
        int v = 0;
        for (int j = 0; j < 6; ++j) v = v * 2 + bits[i + j] - '0';
        out += char(v + (v < 40 ? 48 : 56));
    }
    return out;
}

std::string sentence(const std::string &body)
{
    unsigned sum = 0;
    for (char c : body) sum ^= static_cast<unsigned char>(c);
    const char *hex = "0123456789ABCDEF";
    return "!" + body + "*" + hex[sum >> 4] + hex[sum & 15];
}

std::string make(int type, int length, bool classA = false)
{
    std::string bits(length, '0');
    put(bits, 0, 6, type);
    put(bits, 8, 30, 123456789);
    if (type <= 3 || type == 18 || type == 19) {
        put(bits, classA ? 50 : 46, 10, 123);
        put(bits, classA ? 61 : 57, 28, (1u << 28) - 720000);
        put(bits, classA ? 89 : 85, 27, 31200000);
        put(bits, classA ? 116 : 112, 12, 2712);
        put(bits, classA ? 128 : 124, 9, 270);
    }
    return bits;
}

std::string single(const std::string &bits)
{
    int fill;
    auto encoded = payload(bits, fill);
    return sentence("AIVDM,1,1,,A," + encoded + "," + std::to_string(fill));
}
}

int main()
{
    AisDecoder decoder;
    auto sample = decoder.receive(sentence("AIVDM,1,1,,A,15Muq?P0000G?t@E>4p@EwvN0<0u,0"));
    check(sample && sample->type == 1, "real class A payload");
    for (int type : {1, 2, 3, 18, 19}) {
        auto bits = make(type, type == 19 ? 312 : 168, type <= 3);
        if (type == 19) name(bits, 143, "TEST SHIP");
        auto update = decoder.receive(single(bits));
        check(update && update->type == type && update->mmsi == 123456789, "position identity");
        check(update->latitude && std::abs(*update->latitude - 52) < 1e-8 &&
              update->longitude && std::abs(*update->longitude + 1.2) < 1e-8, "signed position");
        check(update->speedKnots && *update->speedKnots == 12.3 &&
              update->courseDegrees && *update->courseDegrees == 271.2 &&
              update->headingDegrees && *update->headingDegrees == 270, "motion");
        if (type == 19) check(update->name && *update->name == "TEST SHIP", "type 19 name");
    }
    auto unavailable = make(18, 168);
    put(unavailable, 57, 28, 181 * 600000);
    put(unavailable, 85, 27, 91 * 600000);
    put(unavailable, 46, 10, 1023);
    put(unavailable, 112, 12, 3600);
    put(unavailable, 124, 9, 511);
    auto u = decoder.receive(single(unavailable));
    check(u && !u->latitude && !u->longitude && !u->speedKnots &&
          !u->courseDegrees && !u->headingDegrees, "unavailable fields");
    auto a = make(24, 160);
    name(a, 40, "VESSEL");
    u = decoder.receive(single(a));
    check(u && u->name && *u->name == "VESSEL", "type 24 part A");
    put(a, 38, 2, 1);
    check(!decoder.receive(single(a)), "type 24 part B ignored");
    auto five = make(5, 424);
    name(five, 112, "LONG SHIP");
    int fill;
    const auto p = payload(five, fill);
    auto first = sentence("AIVDM,2,1,3,A," + p.substr(0, 40) + ",0");
    auto second = sentence("AIVDM,2,2,3,A," + p.substr(40) + "," + std::to_string(fill));
    check(!decoder.receive(second), "orphan fragment");
    check(!decoder.receive(first), "first fragment");
    u = decoder.receive(second);
    check(u && u->type == 5 && u->name && *u->name == "LONG SHIP", "multipart type 5");
    check(!decoder.receive(second), "completed fragment not reused");
    check(!decoder.receive(first), "restart fragment");
    check(!decoder.receive(sentence("AIVDM,2,2,3,B," + p.substr(40) + "," + std::to_string(fill))), "channel isolation");
    check(decoder.receive(second).has_value(), "channel preserved");
    auto bad = single(make(1, 168, true));
    bad.back() = bad.back() == '0' ? '1' : '0';
    check(!decoder.receive(bad), "bad checksum");
    check(!decoder.receive(sentence("AIVDM,1,1,,A,X,0")), "bad armor");
    check(!decoder.receive(sentence("AIVDM,2,1,3,A,123,1")), "nonfinal fill");
    check(!decoder.receive(single(make(1, 162, true))), "short payload");
    check(!decoder.receive(single(make(4, 168))), "unsupported type");
    check(!decoder.receive(first), "expiry start");
    for (int i = 0; i < 129; ++i) decoder.receive("invalid");
    check(!decoder.receive(second), "fragment expiry");
    std::cout << "AIS decoder fixtures passed\n";
}
