#ifndef LIVE_SCORE_RANGE_H
#define LIVE_SCORE_RANGE_H

#include "event-point/event-calculator.h"
#include "live-score/music-chart.h"

#include <array>

// 上限怎么来的
enum class ScoreMaxSource {
    none,
    skillOrder,   // 最有利的技能发动顺序
    micro,        // 再加上帧级微操：技能、Fever 边缘的 note 提前或延后打进去
};

struct ScoreRange {
    int min = 0;
    int max = 0;
    ScoreMaxSource maxSource = ScoreMaxSource::none;
};

struct DeckScoreRange {
    ScoreRange liveScore;
    // 与 RecommendDeck::score 同义：活动 PT，挑战 Live 和无活动按分数组卡时是歌曲得分
    ScoreRange score;
};

// 全 PERFECT 时的分数区间。下限按最不利的技能顺序（指定顺序时就是那个顺序），
// 上限按最有利的顺序，有谱面数据时再逐个 note 取最好的帧级判定机会。
class LiveScoreRangeCalculator {
public:
    struct Options {
        int liveType = 0;
        std::optional<int> eventType;   // 有值时 score 是活动 PT
        LiveSkillOrder liveSkillOrder = LiveSkillOrder::average;
        std::optional<std::vector<int>> specificSkillOrder;
        std::optional<int> multiTeammateScoreUp;
        std::optional<int> multiTeammatePower;
    };

    LiveScoreRangeCalculator(
        const DataProvider& dataProvider,
        const MusicMeta& musicMeta,
        Options options,
        const MusicRules* rules,
        const MusicChart* chart
    );

    DeckScoreRange calculate(const DeckDetail& deck);

private:
    // 一种帧率下能改变技能或 Fever 归属的 note
    struct MicroOption {
        int8_t activation;   // 第几次技能（从 0 开始），-1 为无技能
        bool great;
        bool fever;
    };
    struct MicroNote {
        double weight;       // note 权重 × combo 系数，和 music_metas 一样按物量和等级归一
        uint8_t nominalSkills;   // 按标称时刻落在哪几次技能里，同 music_metas 的统计
        bool nominalFever;
        uint32_t first;
        uint32_t count;
    };
    struct MicroTable {
        std::vector<MicroNote> notes;
        std::vector<MicroOption> options;
    };
    using Skills = std::array<double, 6>;

    DataProvider dataProvider;
    MusicMeta musicMeta;
    Options options;
    EventCalculator eventCalculator;
    bool multi;
    double baseRate;
    Skills skillRates{};
    double greatFactor = 0;
    std::vector<MicroTable> microTables;

    bool scoreUpPerfectOnly(int skillId) const;
    double microGain(const MicroTable& table, const Skills& skills, const Skills& greatSkills) const;
};

#endif // LIVE_SCORE_RANGE_H
