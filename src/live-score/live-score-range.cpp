#include "live-score/live-score-range.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <numeric>

namespace {

// 技能持续 5 秒，同 music_metas 的统计
constexpr float skillDuration = 5.0f;

int praiseBonus(int liveType, int partyPower) {
    // 同 LiveCalculator：LiveConfig.PraiseScoreFactor / LotteryPraiseCount，每次奖励取整
    return Enums::LiveType::isMulti(liveType) ? 5 * int(std::floor(0.015f * float(partyPower))) : 0;
}

struct Bounds {
    int min = std::numeric_limits<int>::max();
    int orderMax = std::numeric_limits<int>::min();
    int max = std::numeric_limits<int>::min();

    void add(int order, int micro) {
        min = std::min(min, order);
        orderMax = std::max(orderMax, order);
        max = std::max(max, micro);
    }

    ScoreRange range() const {
        return {min, max, max > orderMax ? ScoreMaxSource::micro
            : orderMax > min ? ScoreMaxSource::skillOrder : ScoreMaxSource::none};
    }
};

}

LiveScoreRangeCalculator::LiveScoreRangeCalculator(
    const DataProvider& dataProvider,
    const MusicMeta& musicMeta,
    Options options,
    const MusicRules* rules,
    const MusicChart* chart
) : dataProvider(dataProvider),
    musicMeta(musicMeta),
    options(std::move(options)),
    eventCalculator(dataProvider),
    multi(Enums::LiveType::isMulti(this->options.liveType))
{
    const bool autoLive = Enums::LiveType::isAuto(this->options.liveType);
    const auto& rates = autoLive ? musicMeta.skill_score_auto
        : multi ? musicMeta.skill_score_multi : musicMeta.skill_score_solo;
    if (rates.size() != skillRates.size())
        throw std::runtime_error("music meta needs 6 skill rates");
    std::copy(rates.begin(), rates.end(), skillRates.begin());
    baseRate = autoLive ? musicMeta.base_score_auto
        : multi ? musicMeta.base_score + musicMeta.fever_score * 0.5 : musicMeta.base_score;

    // 自动 Live 不用操作；谱面的技能次数和 music_metas 对不上时只按技能顺序给区间
    if (autoLive || rules == nullptr || chart == nullptr || chart->skill.size() != skillRates.size())
        return;
    float total = 0;
    for (const auto type : chart->type) {
        if (type >= rules->noteWeight.size())
            return;
        total = total + rules->noteWeight[type];
    }
    if (!(total > 0))
        return;
    const double normalize = (1 + double(int(chart->playLevel) - 5) * 0.005) / double(total);
    greatFactor = double(rules->judgeFactor[1]) / double(rules->judgeFactor[0]);

    for (const auto& micro : chart->micro) {
        MicroTable table;
        size_t offset = 0;
        for (size_t i = 0; i < micro.note.size(); ++i) {
            const auto index = micro.note[i];
            const float time = chart->time[index];
            MicroNote note{};
            note.weight = double(rules->noteWeight[chart->type[index]]) * double(rules->comboFactorAt(index + 1)) * normalize;
            for (size_t j = 0; j < chart->skill.size(); ++j) {
                const float start = chart->skill[j];
                if (time >= start && time < float(start + skillDuration))
                    note.nominalSkills |= uint8_t(1u << j);
            }
            note.nominalFever = chart->feverStart.has_value() && time >= *chart->feverStart && time <= *chart->feverEnd;
            note.first = uint32_t(table.options.size());
            note.count = micro.choices[i];
            for (uint32_t k = 0; k < micro.choices[i]; ++k, ++offset) {
                if (micro.skill[offset] > chart->skill.size())
                    throw std::runtime_error("micro skill out of range");
                table.options.push_back({int8_t(int(micro.skill[offset]) - 1), micro.great[offset] != 0, micro.fever[offset] != 0});
            }
            table.notes.push_back(note);
        }
        microTables.push_back(std::move(table));
    }
}

bool LiveScoreRangeCalculator::scoreUpPerfectOnly(int skillId) const {
    const auto& skills = dataProvider.masterData->skills;
    const auto skill = std::find_if(skills.begin(), skills.end(), [skillId](const Skill& it) { return it.id == skillId; });
    if (skill == skills.end())
        return false;
    return std::any_of(skill->skillEffects.begin(), skill->skillEffects.end(), [](const SkillEffect& effect) {
        return effect.activateNotesJudgmentType == Enums::ActivateNotesJudgmentType::perfect
            && effect.skillEffectType != Enums::SkillEffectType::life_recovery;
    });
}

double LiveScoreRangeCalculator::microGain(const MicroTable& table, const Skills& skills, const Skills& greatSkills) const {
    double total = 0;
    for (const auto& note : table.notes) {
        double nominalUp = 0;
        for (size_t i = 0; i < skills.size(); ++i)
            if (note.nominalSkills >> i & 1)
                nominalUp += skills[i];
        const double nominal = (1 + nominalUp / 100) * (multi && note.nominalFever ? 1.5 : 1);
        double best = nominal;
        for (uint32_t k = note.first; k < note.first + note.count; ++k) {
            const auto& option = table.options[k];
            const double up = option.activation < 0 ? 0 : (option.great ? greatSkills : skills)[option.activation];
            best = std::max(best, (option.great ? greatFactor : 1) * (1 + up / 100) * (multi && option.fever ? 1.5 : 1));
        }
        total += note.weight * (best - nominal);
    }
    return total;
}

DeckScoreRange LiveScoreRangeCalculator::calculate(const DeckDetail& deck) {
    const int power = deck.power.total;
    const int cardNum = int(deck.cards.size());
    // 打成 GREAT 时只吃对 GOOD 及以上生效的技能
    std::vector<double> up(cardNum), greatUp(cardNum);
    for (int i = 0; i < cardNum; ++i) {
        up[i] = deck.cards[i].skill.scoreUp;
        greatUp[i] = scoreUpPerfectOnly(deck.cards[i].skill.skillId) ? 0 : up[i];
    }

    // 每种发动顺序下各次技能的加成
    std::vector<std::pair<Skills, Skills>> orders;
    const bool specific = options.liveSkillOrder == LiveSkillOrder::specific && options.specificSkillOrder.has_value();
    int teammatePower = power;
    if (multi) {
        // 同 LiveCalculator：自己的实效为 C 位加其余 20%，队友默认同实效，返场归综合力高的一方
        double self = 0, selfGreat = 0;
        for (int i = 0; i < cardNum; ++i) {
            self += i == 0 ? up[i] : up[i] / 5.;
            selfGreat += i == 0 ? greatUp[i] : greatUp[i] / 5.;
        }
        const double other = options.multiTeammateScoreUp.has_value() ? double(*options.multiTeammateScoreUp) : self;
        const double otherGreat = options.multiTeammateScoreUp.has_value() ? other : selfGreat;
        teammatePower = options.multiTeammatePower.value_or(power);
        const bool teammateEncore = teammatePower > power;
        const Skills all = {self, other, other, other, other, teammateEncore ? other : self};
        const Skills allGreat = {selfGreat, otherGreat, otherGreat, otherGreat, otherGreat, teammateEncore ? otherGreat : selfGreat};
        for (int position = 0; position < 5; ++position) {
            Skills skills = all, great = allGreat;
            for (int i = 0; i < 5; ++i) {
                const int index = specific ? options.specificSkillOrder->at(i) : (i == position ? 0 : 1);
                skills[i] = all[index];
                great[i] = allGreat[index];
            }
            orders.emplace_back(skills, great);
            if (specific)
                break;
        }
    }
    else {
        // 第 6 次固定是 C 位，不足 5 张时中间留空；指定顺序里的 cardNum 指返场的 C 位
        const auto add = [&](const std::vector<int>& order) {
            Skills skills{}, great{};
            for (int i = 0; i < cardNum; ++i) {
                const int card = order[i] == cardNum ? 0 : order[i];
                skills[i] = up[card];
                great[i] = greatUp[card];
            }
            skills[5] = up[0];
            great[5] = greatUp[0];
            orders.emplace_back(skills, great);
        };
        if (specific)
            add(*options.specificSkillOrder);
        else {
            std::vector<int> order(cardNum);
            std::iota(order.begin(), order.end(), 0);
            do add(order);
            while (std::next_permutation(order.begin(), order.end()));
        }
    }

    const double deckBonus = deck.eventBonus.value_or(0) + deck.supportDeckBonus.value_or(0);
    const int bonus = multi ? praiseBonus(options.liveType, power + teammatePower * 4) : 0;
    Bounds live, point;
    for (const auto& [skills, great] : orders) {
        double rate = baseRate;
        for (size_t i = 0; i < skills.size(); ++i)
            rate += skills[i] * skillRates[i] / 100.;
        double gain = 0;
        for (const auto& table : microTables)
            gain = std::max(gain, microGain(table, skills, great));
        const int orderScore = int(rate * power * 4 + bonus);
        const int microScore = int((rate + gain) * power * 4 + bonus);
        live.add(orderScore, microScore);
        if (options.eventType.has_value()) {
            // 队友打不到自己的微操，按同一技能顺序算
            const int teammates = multi ? 4 * int(rate * teammatePower * 4 + bonus) : 0;
            const auto eventPoint = [&](int score) {
                return eventCalculator.getEventPoint(
                    options.liveType, *options.eventType, score, musicMeta.event_rate, deckBonus, 1, teammates);
            };
            point.add(eventPoint(orderScore), eventPoint(microScore));
        }
    }
    DeckScoreRange result;
    result.liveScore = live.range();
    result.score = options.eventType.has_value() ? point.range() : result.liveScore;
    return result;
}
