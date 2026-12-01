#include "live-score/music-chart.h"

#include <algorithm>
#include <cstring>
#include <numeric>
#include <stdexcept>

namespace {

// protobuf 线格式，只覆盖谱面数据用到的类型
class Reader {
    const uint8_t* p;
    const uint8_t* end;

public:
    explicit Reader(std::string_view data)
        : p(reinterpret_cast<const uint8_t*>(data.data())), end(p + data.size()) {}

    bool done() const { return p >= end; }

    uint64_t varint() {
        uint64_t value = 0;
        for (int shift = 0; shift < 64; shift += 7) {
            if (p >= end)
                throw std::runtime_error("truncated varint");
            const uint8_t byte = *p++;
            value |= uint64_t(byte & 0x7f) << shift;
            if (!(byte & 0x80))
                return value;
        }
        throw std::runtime_error("invalid varint");
    }

    float fixed32() {
        if (end - p < 4)
            throw std::runtime_error("truncated fixed32");
        const uint32_t bits = uint32_t(p[0]) | uint32_t(p[1]) << 8 | uint32_t(p[2]) << 16 | uint32_t(p[3]) << 24;
        p += 4;
        float value;
        std::memcpy(&value, &bits, sizeof(value));
        return value;
    }

    std::string_view bytes() {
        const auto size = varint();
        if (size > uint64_t(end - p))
            throw std::runtime_error("truncated bytes");
        std::string_view value(reinterpret_cast<const char*>(p), size_t(size));
        p += size;
        return value;
    }

    void skip(int wire) {
        switch (wire) {
        case 0: varint(); break;
        case 1:
            if (end - p < 8)
                throw std::runtime_error("truncated fixed64");
            p += 8;
            break;
        case 2: bytes(); break;
        case 5: fixed32(); break;
        default: throw std::runtime_error("invalid wire type");
        }
    }
};

void readFloats(Reader& reader, int wire, std::vector<float>& out) {
    if (wire == 2) {
        Reader packed(reader.bytes());
        while (!packed.done())
            out.push_back(packed.fixed32());
    }
    else if (wire == 5)
        out.push_back(reader.fixed32());
    else
        throw std::runtime_error("invalid float field");
}

template <typename T>
void readVarints(Reader& reader, int wire, std::vector<T>& out) {
    if (wire == 2) {
        Reader packed(reader.bytes());
        while (!packed.done())
            out.push_back(T(packed.varint()));
    }
    else if (wire == 0)
        out.push_back(T(reader.varint()));
    else
        throw std::runtime_error("invalid varint field");
}

MusicChartMicro decodeMicro(std::string_view data) {
    MusicChartMicro micro;
    Reader reader(data);
    while (!reader.done()) {
        const auto tag = reader.varint();
        const int wire = int(tag & 7);
        switch (tag >> 3) {
        case 1: micro.fps = uint32_t(reader.varint()); break;
        case 2: readVarints(reader, wire, micro.note); break;
        case 3: readVarints(reader, wire, micro.choices); break;
        case 5: readVarints(reader, wire, micro.skill); break;
        case 6: readVarints(reader, wire, micro.fever); break;
        case 7: readVarints(reader, wire, micro.great); break;
        default: reader.skip(wire);
        }
    }
    const auto total = std::accumulate(micro.choices.begin(), micro.choices.end(), size_t(0));
    if (micro.note.size() != micro.choices.size() || micro.skill.size() != total
        || micro.fever.size() != total || micro.great.size() != total)
        throw std::runtime_error("micro columns do not match");
    return micro;
}

}

float MusicRules::comboFactorAt(uint32_t combo) const {
    const auto it = std::lower_bound(comboTo.begin(), comboTo.end(), combo);
    return comboFactor[std::min(size_t(it - comboTo.begin()), comboFactor.size() - 1)];
}

MusicRules MusicRules::decode(std::string_view data) {
    MusicRules rules;
    Reader reader(data);
    while (!reader.done()) {
        const auto tag = reader.varint();
        const int wire = int(tag & 7);
        switch (tag >> 3) {
        case 1: readFloats(reader, wire, rules.noteWeight); break;
        case 2: readVarints(reader, wire, rules.comboTo); break;
        case 3: readFloats(reader, wire, rules.comboFactor); break;
        case 4: readFloats(reader, wire, rules.judgeFactor); break;
        default: reader.skip(wire);
        }
    }
    if (rules.noteWeight.empty() || rules.comboFactor.empty() || rules.comboTo.size() != rules.comboFactor.size()
        || rules.judgeFactor.size() < 2 || rules.judgeFactor[0] <= 0)
        throw std::runtime_error("invalid music rules");
    return rules;
}

MusicChart MusicChart::decode(std::string_view data) {
    MusicChart chart;
    Reader reader(data);
    while (!reader.done()) {
        const auto tag = reader.varint();
        const int wire = int(tag & 7);
        switch (tag >> 3) {
        case 1: chart.playLevel = uint32_t(reader.varint()); break;
        case 2: readFloats(reader, wire, chart.time); break;
        case 3: readVarints(reader, wire, chart.type); break;
        case 5: readFloats(reader, wire, chart.skill); break;
        case 6: chart.feverStart = reader.fixed32(); break;
        case 7: chart.feverEnd = reader.fixed32(); break;
        case 8: chart.micro.push_back(decodeMicro(reader.bytes())); break;
        default: reader.skip(wire);
        }
    }
    if (chart.time.size() != chart.type.size() || chart.feverStart.has_value() != chart.feverEnd.has_value())
        throw std::runtime_error("invalid music chart");
    for (const auto& micro : chart.micro)
        for (const auto note : micro.note)
            if (note >= chart.time.size())
                throw std::runtime_error("micro note out of range");
    return chart;
}
