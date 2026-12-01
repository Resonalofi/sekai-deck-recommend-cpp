#ifndef MUSIC_CHART_H
#define MUSIC_CHART_H

#include <cstdint>
#include <optional>
#include <string_view>
#include <vector>

// 谱面数据，格式见 Resona-Asset-Updater internal/musicmeta/musicmeta.proto。

struct MusicRules {
    std::vector<float> noteWeight;     // 下标为 NoteType
    std::vector<uint32_t> comboTo;     // 各档最后一个 combo 数，升序
    std::vector<float> comboFactor;
    std::vector<float> judgeFactor;    // 下标为 Judgment：0 PERFECT、1 GREAT

    static MusicRules decode(std::string_view data);

    // combo 数所在档位的系数
    float comboFactorAt(uint32_t combo) const;
};

// 一种帧率下的帧级判定机会，各列按选项展开
struct MusicChartMicro {
    uint32_t fps = 0;
    std::vector<uint32_t> note;
    std::vector<uint32_t> choices;
    std::vector<uint32_t> skill;       // 0 为无技能，n 为第 n 次技能
    std::vector<uint8_t> fever;
    std::vector<uint8_t> great;
};

struct MusicChart {
    uint32_t playLevel = 0;
    std::vector<float> time;
    std::vector<uint32_t> type;
    std::vector<float> skill;          // 技能发动时刻
    std::optional<float> feverStart;
    std::optional<float> feverEnd;
    std::vector<MusicChartMicro> micro;

    static MusicChart decode(std::string_view data);
};

#endif // MUSIC_CHART_H
