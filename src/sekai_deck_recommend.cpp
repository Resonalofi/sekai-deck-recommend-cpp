#include "deck-recommend/event-deck-recommend.h"
#include "deck-recommend/challenge-live-deck-recommend.h"
#include "deck-recommend/mysekai-deck-recommend.h"
#include "deck-recommend/deck-simulation.h"
#include "data-provider/static-data.h"
#include "live-score/live-score-range.h"

#include <algorithm>
#include <iostream>
#include <chrono>
#include <fstream>

#ifdef __EMSCRIPTEN__
#include <emscripten/bind.h>
#include <emscripten/val.h>
#elif defined(SEKAI_DECK_RECOMMEND_PYTHON)
#include <pybind11/pybind11.h>
#include <pybind11/stl.h>
namespace py = pybind11;
#else
#include "sekai_deck_recommend/native.h"
#endif


// 初始化静态数据路径
void init_data_path(const std::string& path) {
    setStaticDataDir(path);
}


static const std::map<std::string, Region> REGION_ENUM_MAP = {
    {"jp", Region::JP},
    {"tw", Region::TW},
    {"en", Region::EN},
    {"kr", Region::KR},
    {"cn", Region::CN},
};

static const std::string DEFAULT_TARGET = "score";
static const std::set<std::string> VALID_TARGETS = {
    "score",
    "skill",
    "power",
    "bonus",
};

static const std::string DEFAULT_ALGORITHM = "ga";
static const std::set<std::string> VALID_ALGORITHMS = {
    "dfs",
    "ga",
};

static const std::map<RecommendAlgorithm, std::string> ALGORITHM_NAME_MAP = {
    {RecommendAlgorithm::DFS, "dfs"},
    {RecommendAlgorithm::GA, "ga"},
};

static RecommendAlgorithm parseAlgorithm(const std::string& name) {
    if (!VALID_ALGORITHMS.count(name))
        throw std::invalid_argument("Invalid algorithm: " + name);
    return name == "dfs" ? RecommendAlgorithm::DFS : RecommendAlgorithm::GA;
}

static const std::set<std::string> VALID_MUSIC_DIFFS = {
    "easy",
    "normal",
    "hard",
    "expert",
    "master",
    "append"
};
static const std::set<std::string> VALID_LIVE_TYPES = {
    "multi",
    "solo",
    "challenge",
    "cheerful",
    "auto",
    "mysekai",
    "challenge_auto",
};
static const std::set<std::string> VALID_RARITY_TYPES = {
    "rarity_4",
    "rarity_birthday",
    "rarity_3",
    "rarity_2",
    "rarity_1"
};
static const std::set<std::string> VALID_UNIT_TYPES = {
    "light_sound",
    "idol",
    "street",
    "theme_park",
    "school_refusal",
    "piapro",
};
static const std::set<std::string> VALID_EVENT_ATTRS = {
    "mysterious",
    "cool",
    "pure",
    "cute",
    "happy",
};
static const std::set<std::string> VALID_EVENT_TYPES = {
    "marathon",
    "cheerful_carnival",
    "world_bloom",
};

static const std::string DEFAULT_SKILL_REFERENCE_CHOOSE_STRATEGY = "average";
static const std::set<std::string> VALID_SKILL_REFERENCE_CHOOSE_STRATEGIES = {
    "average",
    "max",
    "min",
};

static const std::string DEFAULT_SKILL_ORDER_CHOOSE_STRATEGY = "average";
static const std::set<std::string> VALID_SKILL_ORDER_CHOOSE_STRATEGIES = {
    "average",
    "max",
    "min",
    "specific",
};

#ifdef SEKAI_DECK_RECOMMEND_PYTHON
static json jsonFromPyObject(const py::handle& value) {
    if (value.is_none())
        return nullptr;
    if (py::isinstance<py::bool_>(value))
        return value.cast<bool>();
    if (py::isinstance<py::int_>(value))
        return value.cast<long long>();
    if (py::isinstance<py::float_>(value))
        return value.cast<double>();
    if (py::isinstance<py::str>(value))
        return value.cast<std::string>();
    if (py::isinstance<py::dict>(value)) {
        json result = json::object();
        for (const auto& item : value.cast<py::dict>()) {
            std::string key;
            if (py::isinstance<py::str>(item.first))
                key = item.first.cast<std::string>();
            else
                key = std::to_string(item.first.cast<int>());
            result[key] = jsonFromPyObject(item.second);
        }
        return result;
    }
    if (py::isinstance<py::list>(value) || py::isinstance<py::tuple>(value)) {
        json result = json::array();
        for (const auto& item : py::reinterpret_borrow<py::iterable>(value))
            result.push_back(jsonFromPyObject(item));
        return result;
    }
    throw std::invalid_argument("simulation config contains unsupported Python value");
}
#endif

static int configKeyToInt(const std::string& key, const std::string& field) {
    if (key.empty())
        throw std::invalid_argument(field + " contains an empty key");
    int value = 0;
    for (const char c : key) {
        if (c < '0' || c > '9')
            throw std::invalid_argument(field + " contains a non-numeric key: " + key);
        value = value * 10 + (c - '0');
    }
    return value;
}

static AreaItemSimulationMode parseAreaItemSimulationMode(const std::string& mode) {
    if (mode == "current") return AreaItemSimulationMode::Current;
    if (mode == "empty") return AreaItemSimulationMode::Empty;
    if (mode == "max") return AreaItemSimulationMode::Max;
    if (mode == "uniform") return AreaItemSimulationMode::Uniform;
    if (mode == "minimum") return AreaItemSimulationMode::Minimum;
    throw std::invalid_argument("Invalid area_item_config.mode: " + mode);
}

static CharacterRankSimulationMode parseCharacterRankSimulationMode(const std::string& mode) {
    if (mode == "current") return CharacterRankSimulationMode::Current;
    if (mode == "max") return CharacterRankSimulationMode::Max;
    if (mode == "fixed") return CharacterRankSimulationMode::Fixed;
    throw std::invalid_argument("Invalid character_rank_config.mode: " + mode);
}

static AreaItemSimulationConfig areaItemConfigFromJson(const json& data) {
    if (!data.is_object())
        throw std::invalid_argument("area_item_config must be an object");
    AreaItemSimulationConfig result;
    result.mode = parseAreaItemSimulationMode(data.value("mode", "current"));
    if (data.contains("level") && !data.at("level").is_null())
        result.level = data.at("level").get<int>();
    if (const auto items = data.find("items"); items != data.end()) {
        if (!items->is_object())
            throw std::invalid_argument("area_item_config.items must be an object");
        for (const auto& [key, value] : items->items())
            result.itemLevels[configKeyToInt(key, "area_item_config.items")] = value.get<int>();
    }
    else {
        // 允许直接使用 {"12": 15, "13": 8} 作为逐家具配置。
        for (const auto& [key, value] : data.items()) {
            if (key == "mode" || key == "level")
                continue;
            result.itemLevels[configKeyToInt(key, "area_item_config")] = value.get<int>();
        }
    }
    return result;
}

static CharacterRankSimulationConfig characterRankConfigFromJson(const json& data) {
    if (!data.is_object())
        throw std::invalid_argument("character_rank_config must be an object");
    CharacterRankSimulationConfig result;
    result.mode = parseCharacterRankSimulationMode(data.value("mode", "current"));
    if (data.contains("level") && !data.at("level").is_null())
        result.level = data.at("level").get<int>();
    if (const auto overrides = data.find("overrides"); overrides != data.end()) {
        if (!overrides->is_object())
            throw std::invalid_argument("character_rank_config.overrides must be an object");
        for (const auto& [key, value] : overrides->items())
            result.overrides[configKeyToInt(key, "character_rank_config.overrides")] = value.get<int>();
    }
    return result;
}

static HonorSimulationConfig honorConfigFromJson(const json& data) {
    if (!data.is_object())
        throw std::invalid_argument("honor_config must be an object");
    HonorSimulationConfig result;
    const auto mode = data.value("mode", "current");
    if (mode == "current") result.useCurrent = true;
    else if (mode == "none") result.useCurrent = false;
    else throw std::invalid_argument("Invalid honor_config.mode: " + mode);
    if (const auto overrides = data.find("overrides"); overrides != data.end()) {
        if (!overrides->is_object())
            throw std::invalid_argument("honor_config.overrides must be an object");
        for (const auto& [key, value] : overrides->items()) {
            if (!value.is_object())
                throw std::invalid_argument("honor_config.overrides values must be objects");
            HonorSimulationOverride item;
            if (value.contains("enabled") && !value.at("enabled").is_null())
                item.enabled = value.at("enabled").get<bool>();
            if (value.contains("level") && !value.at("level").is_null())
                item.level = value.at("level").get<int>();
            result.overrides[configKeyToInt(key, "honor_config.overrides")] = item;
        }
    }
    return result;
}

static MysekaiSimulationConfig mysekaiConfigFromJson(const json& data) {
    if (!data.is_object())
        throw std::invalid_argument("mysekai_config must be an object");
    MysekaiSimulationConfig result;
    if (const auto fixtures = data.find("fixtures"); fixtures != data.end()) {
        if (!fixtures->is_object())
            throw std::invalid_argument("mysekai_config.fixtures must be an object");
        MysekaiFixtureSimulationConfig config;
        const auto mode = fixtures->value("mode", "current");
        if (mode == "current") config.useCurrent = true;
        else if (mode == "none") config.useCurrent = false;
        else throw std::invalid_argument("Invalid mysekai_config.fixtures.mode: " + mode);
        if (const auto rates = fixtures->find("rates"); rates != fixtures->end()) {
            if (!rates->is_object())
                throw std::invalid_argument("mysekai_config.fixtures.rates must be an object");
            for (const auto& [key, value] : rates->items())
                config.bonusRatePercent[configKeyToInt(key, "mysekai_config.fixtures.rates")] = value.get<double>();
        }
        result.fixtures = std::move(config);
    }
    if (const auto gates = data.find("gates"); gates != data.end()) {
        if (!gates->is_object())
            throw std::invalid_argument("mysekai_config.gates must be an object");
        MysekaiGateSimulationConfig config;
        const auto mode = gates->value("mode", "current");
        if (mode == "current") config.useCurrent = true;
        else if (mode == "none") config.useCurrent = false;
        else throw std::invalid_argument("Invalid mysekai_config.gates.mode: " + mode);
        if (const auto overrides = gates->find("overrides"); overrides != gates->end()) {
            if (!overrides->is_object())
                throw std::invalid_argument("mysekai_config.gates.overrides must be an object");
            for (const auto& [key, value] : overrides->items()) {
                if (!value.is_object())
                    throw std::invalid_argument("mysekai_config.gates.overrides values must be objects");
                MysekaiGateSimulationOverride item;
                if (value.contains("enabled") && !value.at("enabled").is_null())
                    item.enabled = value.at("enabled").get<bool>();
                if (value.contains("level") && !value.at("level").is_null())
                    item.level = value.at("level").get<int>();
                config.overrides[configKeyToInt(key, "mysekai_config.gates.overrides")] = item;
            }
        }
        result.gates = std::move(config);
    }
    if (const auto canvas = data.find("canvas"); canvas != data.end()) {
        if (!canvas->is_object())
            throw std::invalid_argument("mysekai_config.canvas must be an object");
        MysekaiCanvasSimulationConfig config;
        const auto mode = canvas->value("mode", "current");
        if (mode == "current") config.useCurrent = true;
        else if (mode == "none") config.useCurrent = false;
        else throw std::invalid_argument("Invalid mysekai_config.canvas.mode: " + mode);
        for (const auto* key : {"include", "exclude"}) {
            const auto values = canvas->find(key);
            if (values == canvas->end()) continue;
            if (!values->is_array())
                throw std::invalid_argument(std::string("mysekai_config.canvas.") + key + " must be an array");
            for (const auto& value : *values) {
                const int cardId = value.get<int>();
                if (key == std::string("include")) config.include.insert(cardId);
                else config.exclude.insert(cardId);
            }
        }
        for (const auto cardId : config.include)
            if (config.exclude.count(cardId))
                throw std::invalid_argument("mysekai_config.canvas include/exclude overlap for cardId=" + std::to_string(cardId));
        result.canvas = std::move(config);
    }
    return result;
}

// 用户数据缓存
struct PyUserData {
    std::shared_ptr<UserData> user_data;

    void load_from_file(const std::string& path) {
        user_data = std::make_shared<UserData>();
        user_data->loadFromFile(path);
    }

    void load_from_bytes(const std::string& bytes) {
        user_data = std::make_shared<UserData>();
        user_data->loadFromString(bytes);
    }
};

// python传入的card config
struct PyCardConfig {
    std::optional<bool> disable;
    std::optional<bool> level_max;
    std::optional<bool> episode_read;
    std::optional<bool> canvas;
    std::optional<int> master_rank;
    std::optional<int> skill_level;

#ifdef SEKAI_DECK_RECOMMEND_PYTHON
    py::dict to_dict() const {
        py::dict result;
        if (disable.has_value())        result["disable"] = disable.value();
        if (level_max.has_value())      result["level_max"] = level_max.value();
        if (episode_read.has_value())   result["episode_read"] = episode_read.value();
        if (canvas.has_value())         result["canvas"] = canvas.value();
        if (master_rank.has_value())    result["master_rank"] = master_rank.value();
        if (skill_level.has_value())    result["skill_level"] = skill_level.value();
        return result;
    }
    static PyCardConfig from_dict(const py::dict& dict) {
        PyCardConfig config;
        if (dict.contains("disable"))        config.disable = dict["disable"].cast<bool>();
        if (dict.contains("level_max"))      config.level_max = dict["level_max"].cast<bool>();
        if (dict.contains("episode_read"))   config.episode_read = dict["episode_read"].cast<bool>();
        if (dict.contains("canvas"))         config.canvas = dict["canvas"].cast<bool>();
        if (dict.contains("master_rank"))    config.master_rank = dict["master_rank"].cast<int>();
        if (dict.contains("skill_level"))    config.skill_level = dict["skill_level"].cast<int>();
        return config;
    }
#endif
};

// python传入的单独card config
struct PySingleCardConfig {
    int card_id;
    std::optional<bool> disable;
    std::optional<bool> level_max;
    std::optional<bool> episode_read;
    std::optional<bool> canvas;
    std::optional<int> master_rank;
    std::optional<int> skill_level;
    std::optional<std::string> skill_form;

#ifdef SEKAI_DECK_RECOMMEND_PYTHON
    py::dict to_dict() const {
        py::dict result;
        result["card_id"] = card_id;
        if (disable.has_value())        result["disable"] = disable.value();
        if (level_max.has_value())      result["level_max"] = level_max.value();
        if (episode_read.has_value())   result["episode_read"] = episode_read.value();
        if (canvas.has_value())         result["canvas"] = canvas.value();
        if (master_rank.has_value())    result["master_rank"] = master_rank.value();
        if (skill_level.has_value())    result["skill_level"] = skill_level.value();
        if (skill_form.has_value())     result["skill_form"] = skill_form.value();
        return result;
    }
    static PySingleCardConfig from_dict(const py::dict& dict) {
        PySingleCardConfig config;
        config.card_id = dict["card_id"].cast<int>();
        if (dict.contains("disable"))        config.disable = dict["disable"].cast<bool>();
        if (dict.contains("level_max"))      config.level_max = dict["level_max"].cast<bool>();
        if (dict.contains("episode_read"))   config.episode_read = dict["episode_read"].cast<bool>();
        if (dict.contains("canvas"))         config.canvas = dict["canvas"].cast<bool>();
        if (dict.contains("master_rank"))    config.master_rank = dict["master_rank"].cast<int>();
        if (dict.contains("skill_level"))    config.skill_level = dict["skill_level"].cast<int>();
        if (dict.contains("skill_form"))     config.skill_form = dict["skill_form"].cast<std::string>();
        return config;
    }
#endif
};

// python传入的遗传算法参数
struct PyGaOptions {
    std::optional<int> seed;
    std::optional<bool> debug;
    std::optional<int> max_iter;
    std::optional<int> max_no_improve_iter;
    std::optional<int> pop_size;
    std::optional<int> parent_size;
    std::optional<int> elite_size;
    std::optional<double> crossover_rate;
    std::optional<double> base_mutation_rate;
    std::optional<double> no_improve_iter_to_mutation_rate;

#ifdef SEKAI_DECK_RECOMMEND_PYTHON
    py::dict to_dict() const {
        py::dict result;
        if (seed.has_value())                        result["seed"] = seed.value();
        if (debug.has_value())                       result["debug"] = debug.value();
        if (max_iter.has_value())                    result["max_iter"] = max_iter.value();
        if (max_no_improve_iter.has_value())         result["max_no_improve_iter"] = max_no_improve_iter.value();
        if (pop_size.has_value())                    result["pop_size"] = pop_size.value();
        if (parent_size.has_value())                 result["parent_size"] = parent_size.value();
        if (elite_size.has_value())                  result["elite_size"] = elite_size.value();
        if (crossover_rate.has_value())              result["crossover_rate"] = crossover_rate.value();
        if (base_mutation_rate.has_value())          result["base_mutation_rate"] = base_mutation_rate.value();
        if (no_improve_iter_to_mutation_rate.has_value())
            result["no_improve_iter_to_mutation_rate"] = no_improve_iter_to_mutation_rate.value();
        return result;
    }
    static PyGaOptions from_dict(const py::dict& dict) {
        PyGaOptions options;
        if (dict.contains("seed"))                        options.seed = dict["seed"].cast<int>();
        if (dict.contains("debug"))                       options.debug = dict["debug"].cast<bool>();
        if (dict.contains("max_iter"))                    options.max_iter = dict["max_iter"].cast<int>();
        if (dict.contains("max_no_improve_iter"))         options.max_no_improve_iter = dict["max_no_improve_iter"].cast<int>();
        if (dict.contains("pop_size"))                    options.pop_size = dict["pop_size"].cast<int>();
        if (dict.contains("parent_size"))                 options.parent_size = dict["parent_size"].cast<int>();
        if (dict.contains("elite_size"))                  options.elite_size = dict["elite_size"].cast<int>();
        if (dict.contains("crossover_rate"))              options.crossover_rate = dict["crossover_rate"].cast<double>();
        if (dict.contains("base_mutation_rate"))          options.base_mutation_rate = dict["base_mutation_rate"].cast<double>();
        if (dict.contains("no_improve_iter_to_mutation_rate"))
            options.no_improve_iter_to_mutation_rate = dict["no_improve_iter_to_mutation_rate"].cast<double>();
        return options;
    }
#endif
};

// python传入的推荐参数
struct PyDeckRecommendOptions {
    std::optional<std::string> target;
    std::optional<std::string> algorithm;
    std::optional<std::vector<std::string>> algorithms;
    std::optional<bool> parallel_algorithms;
    std::optional<std::string> region;
    std::optional<std::string> user_data_file_path;
    std::optional<std::string> user_data_str;
    std::optional<PyUserData> user_data;
    std::optional<std::string> live_type;
    std::optional<int> music_id;
    std::optional<std::string> music_diff;
    std::optional<int> event_id;
    std::optional<std::string> event_me_unit;
    std::optional<std::string> event_attr;
    std::optional<std::string> event_unit;
    std::optional<std::string> event_type;
    std::optional<int> world_bloom_event_turn;
    std::optional<int> world_bloom_event_group;
    std::optional<int> world_bloom_character_id;
    std::optional<int> challenge_live_character_id;
    std::optional<int> limit;
    std::optional<int> member;
    std::optional<int> timeout_ms;
    std::optional<PyCardConfig> rarity_1_config;
    std::optional<PyCardConfig> rarity_2_config;
    std::optional<PyCardConfig> rarity_3_config;
    std::optional<PyCardConfig> rarity_birthday_config;
    std::optional<PyCardConfig> rarity_4_config;
    std::optional<std::vector<PySingleCardConfig>> single_card_configs;
    std::optional<bool> filter_other_unit;
    std::optional<std::vector<int>> fixed_cards;
    std::optional<std::vector<int>> fixed_characters;
    std::optional<bool> own_all_bonus_cards;
    std::optional<std::string> bonus_card_attr;
    std::optional<std::string> bonus_card_unit;
    std::optional<PyCardConfig> bonus_card_config;
    std::optional<std::vector<int>> target_bonus_list;
    std::optional<std::string> skill_reference_choose_strategy;
    std::optional<bool> keep_after_training_state;
    std::optional<std::string> multi_unit_bonus_evaluation;
    std::optional<int> multi_live_teammate_score_up;
    std::optional<int> multi_live_teammate_power;
    std::optional<bool> best_skill_as_leader;
    std::optional<double> multi_live_score_up_lower_bound;
    std::optional<std::string> skill_order_choose_strategy;
    std::optional<std::vector<int>> specific_skill_order;
    std::optional<PyGaOptions> ga_options;

#ifdef SEKAI_DECK_RECOMMEND_PYTHON
    std::optional<py::dict> area_item_config;
    std::optional<py::dict> character_rank_config;
    std::optional<py::dict> honor_config;
    std::optional<py::dict> mysekai_config;
#else
    std::optional<json> area_item_config;
    std::optional<json> character_rank_config;
    std::optional<json> honor_config;
    std::optional<json> mysekai_config;
#endif

#ifdef SEKAI_DECK_RECOMMEND_PYTHON
    py::dict to_dict() const {
        if (user_data.has_value()) 
            throw std::runtime_error("Cannot be converted to dict when user_data is set.");
        py::dict result;
        if (target.has_value())                result["target"] = target.value();
        if (algorithm.has_value())             result["algorithm"] = algorithm.value();
        if (algorithms.has_value())            result["algorithms"] = algorithms.value();
        if (parallel_algorithms.has_value())   result["parallel_algorithms"] = parallel_algorithms.value();
        if (region.has_value())                result["region"] = region.value();
        if (user_data_file_path.has_value())   result["user_data_file_path"] = user_data_file_path.value();
        if (user_data_str.has_value())         result["user_data_str"] = user_data_str.value();       
        if (live_type.has_value())             result["live_type"] = live_type.value();
        if (music_id.has_value())              result["music_id"] = music_id.value();
        if (music_diff.has_value())            result["music_diff"] = music_diff.value();
        if (event_id.has_value())              result["event_id"] = event_id.value();
        if (event_me_unit.has_value())
            result["event_me_unit"] = event_me_unit.value();
        if (event_attr.has_value())            result["event_attr"] = event_attr.value();
        if (event_unit.has_value())            result["event_unit"] = event_unit.value();
        if (event_type.has_value())            result["event_type"] = event_type.value();
        if (world_bloom_event_turn.has_value())
            result["world_bloom_event_turn"] = world_bloom_event_turn.value();
        if (world_bloom_event_group.has_value())
            result["world_bloom_event_group"] = world_bloom_event_group.value();
        if (world_bloom_character_id.has_value())
            result["world_bloom_character_id"] = world_bloom_character_id.value();
        if (challenge_live_character_id.has_value())
            result["challenge_live_character_id"] = challenge_live_character_id.value();
        if (limit.has_value())                 result["limit"] = limit.value();
        if (member.has_value())                result["member"] = member.value();
        if (timeout_ms.has_value())            result["timeout_ms"] = timeout_ms.value();
        if (rarity_1_config.has_value())
            result["rarity_1_config"] = rarity_1_config->to_dict();
        if (rarity_2_config.has_value())
            result["rarity_2_config"] = rarity_2_config->to_dict();
        if (rarity_3_config.has_value())
            result["rarity_3_config"] = rarity_3_config->to_dict();
        if (rarity_birthday_config.has_value())
            result["rarity_birthday_config"] = rarity_birthday_config->to_dict();
        if (rarity_4_config.has_value())
            result["rarity_4_config"] = rarity_4_config->to_dict();
        if (single_card_configs.has_value()) {
            py::list configs;
            for (const auto& config : single_card_configs.value()) 
                configs.append(config.to_dict());
            result["single_card_configs"] = configs;
        }
        if (filter_other_unit.has_value())
            result["filter_other_unit"] = filter_other_unit.value();
        if (fixed_cards.has_value())
            result["fixed_cards"] = fixed_cards.value();
        if (fixed_characters.has_value())
            result["fixed_characters"] = fixed_characters.value();
        if (own_all_bonus_cards.has_value())
            result["own_all_bonus_cards"] = own_all_bonus_cards.value();
        if (bonus_card_attr.has_value())
            result["bonus_card_attr"] = bonus_card_attr.value();
        if (bonus_card_unit.has_value())
            result["bonus_card_unit"] = bonus_card_unit.value();
        if (bonus_card_config.has_value())
            result["bonus_card_config"] = bonus_card_config->to_dict();
        if (target_bonus_list.has_value())
            result["target_bonus_list"] = target_bonus_list.value();
        if (skill_reference_choose_strategy.has_value())
            result["skill_reference_choose_strategy"] = skill_reference_choose_strategy.value();
        if (keep_after_training_state.has_value())
            result["keep_after_training_state"] = keep_after_training_state.value();
        if (multi_unit_bonus_evaluation.has_value())
            result["multi_unit_bonus_evaluation"] = multi_unit_bonus_evaluation.value();
        if (multi_live_teammate_score_up.has_value())
            result["multi_live_teammate_score_up"] = multi_live_teammate_score_up.value();
        if (multi_live_teammate_power.has_value())
            result["multi_live_teammate_power"] = multi_live_teammate_power.value();
        if (best_skill_as_leader.has_value())
            result["best_skill_as_leader"] = best_skill_as_leader.value();
        if (multi_live_score_up_lower_bound.has_value())
            result["multi_live_score_up_lower_bound"] = multi_live_score_up_lower_bound.value();
        if (skill_order_choose_strategy.has_value())
            result["skill_order_choose_strategy"] = skill_order_choose_strategy.value();
        if (specific_skill_order.has_value())
            result["specific_skill_order"] = specific_skill_order.value();
        
        if (ga_options.has_value())
            result["ga_options"] = ga_options->to_dict();
#ifdef SEKAI_DECK_RECOMMEND_PYTHON
        if (area_item_config.has_value())
            result["area_item_config"] = area_item_config.value();
        if (character_rank_config.has_value())
            result["character_rank_config"] = character_rank_config.value();
        if (honor_config.has_value())
            result["honor_config"] = honor_config.value();
        if (mysekai_config.has_value())
            result["mysekai_config"] = mysekai_config.value();
#endif
        return result;
    }

    static PyDeckRecommendOptions from_dict(const py::dict& dict) {
        PyDeckRecommendOptions options;
        if (dict.contains("target"))                options.target = dict["target"].cast<std::string>();
        if (dict.contains("algorithm"))             options.algorithm = dict["algorithm"].cast<std::string>();
        if (dict.contains("algorithms"))            options.algorithms = dict["algorithms"].cast<std::vector<std::string>>();
        if (dict.contains("parallel_algorithms"))   options.parallel_algorithms = dict["parallel_algorithms"].cast<bool>();
        if (dict.contains("region"))                options.region = dict["region"].cast<std::string>();
        if (dict.contains("user_data_file_path"))   options.user_data_file_path = dict["user_data_file_path"].cast<std::string>();
        if (dict.contains("user_data_str"))         options.user_data_str = dict["user_data_str"].cast<py::bytes>();
        if (dict.contains("live_type"))             options.live_type = dict["live_type"].cast<std::string>();
        if (dict.contains("music_id"))              options.music_id = dict["music_id"].cast<int>();
        if (dict.contains("music_diff"))            options.music_diff = dict["music_diff"].cast<std::string>();
        if (dict.contains("event_id"))              options.event_id = dict["event_id"].cast<int>();
        if (dict.contains("event_me_unit"))
            options.event_me_unit = dict["event_me_unit"].cast<std::string>();
        if (dict.contains("event_attr"))            options.event_attr = dict["event_attr"].cast<std::string>();
        if (dict.contains("event_unit"))            options.event_unit = dict["event_unit"].cast<std::string>();
        if (dict.contains("event_type"))            options.event_type = dict["event_type"].cast<std::string>();
        if (dict.contains("world_bloom_character_id"))
            options.world_bloom_character_id = dict["world_bloom_character_id"].cast<int>();
        if (dict.contains("world_bloom_event_turn"))
            options.world_bloom_event_turn = dict["world_bloom_event_turn"].cast<int>();
        if (dict.contains("world_bloom_event_group"))
            options.world_bloom_event_group = dict["world_bloom_event_group"].cast<int>();
        if (dict.contains("challenge_live_character_id"))
            options.challenge_live_character_id = dict["challenge_live_character_id"].cast<int>();
        if (dict.contains("limit"))                 options.limit = dict["limit"].cast<int>();
        if (dict.contains("member"))                options.member = dict["member"].cast<int>();
        if (dict.contains("timeout_ms"))            options.timeout_ms = dict["timeout_ms"].cast<int>();

        if (dict.contains("rarity_1_config"))
            options.rarity_1_config = PyCardConfig::from_dict(dict["rarity_1_config"].cast<py::dict>());
        if (dict.contains("rarity_2_config"))
            options.rarity_2_config = PyCardConfig::from_dict(dict["rarity_2_config"].cast<py::dict>());
        if (dict.contains("rarity_3_config"))
            options.rarity_3_config = PyCardConfig::from_dict(dict["rarity_3_config"].cast<py::dict>());
        if (dict.contains("rarity_birthday_config"))
            options.rarity_birthday_config = PyCardConfig::from_dict(dict["rarity_birthday_config"].cast<py::dict>());
        if (dict.contains("rarity_4_config"))
            options.rarity_4_config = PyCardConfig::from_dict(dict["rarity_4_config"].cast<py::dict>());    
        if (dict.contains("single_card_configs")) {
            options.single_card_configs = std::vector<PySingleCardConfig>();
            for (const auto& item : dict["single_card_configs"].cast<py::list>()) {
                options.single_card_configs->push_back(PySingleCardConfig::from_dict(item.cast<py::dict>()));
            }
        }
        
        if (dict.contains("filter_other_unit"))
            options.filter_other_unit = dict["filter_other_unit"].cast<bool>();
        if (dict.contains("fixed_cards"))
            options.fixed_cards = dict["fixed_cards"].cast<std::vector<int>>();
        if (dict.contains("fixed_characters"))
            options.fixed_characters = dict["fixed_characters"].cast<std::vector<int>>();
        if (dict.contains("own_all_bonus_cards"))
            options.own_all_bonus_cards = dict["own_all_bonus_cards"].cast<bool>();
        if (dict.contains("bonus_card_attr"))
            options.bonus_card_attr = dict["bonus_card_attr"].cast<std::string>();
        if (dict.contains("bonus_card_unit"))
            options.bonus_card_unit = dict["bonus_card_unit"].cast<std::string>();
        if (dict.contains("bonus_card_config"))
            options.bonus_card_config = PyCardConfig::from_dict(dict["bonus_card_config"].cast<py::dict>());
        if (dict.contains("target_bonus_list"))
            options.target_bonus_list = dict["target_bonus_list"].cast<std::vector<int>>();
        if (dict.contains("skill_reference_choose_strategy"))
            options.skill_reference_choose_strategy = dict["skill_reference_choose_strategy"].cast<std::string>();
        if (dict.contains("keep_after_training_state"))
            options.keep_after_training_state = dict["keep_after_training_state"].cast<bool>();
        if (dict.contains("multi_unit_bonus_evaluation"))
            options.multi_unit_bonus_evaluation = dict["multi_unit_bonus_evaluation"].cast<std::string>();
        if (dict.contains("multi_live_teammate_score_up"))
            options.multi_live_teammate_score_up = dict["multi_live_teammate_score_up"].cast<int>();
        if (dict.contains("multi_live_teammate_power"))
            options.multi_live_teammate_power = dict["multi_live_teammate_power"].cast<int>();
        if (dict.contains("best_skill_as_leader"))
            options.best_skill_as_leader = dict["best_skill_as_leader"].cast<bool>();
        if (dict.contains("multi_live_score_up_lower_bound"))
            options.multi_live_score_up_lower_bound = dict["multi_live_score_up_lower_bound"].cast<double>();
        if (dict.contains("skill_order_choose_strategy"))
            options.skill_order_choose_strategy = dict["skill_order_choose_strategy"].cast<std::string>();
        if (dict.contains("specific_skill_order"))
            options.specific_skill_order = dict["specific_skill_order"].cast<std::vector<int>>();

        if (dict.contains("ga_options"))
            options.ga_options = PyGaOptions::from_dict(dict["ga_options"].cast<py::dict>());
        if (dict.contains("area_item_config"))
            options.area_item_config = dict["area_item_config"].cast<py::dict>();
        if (dict.contains("character_rank_config"))
            options.character_rank_config = dict["character_rank_config"].cast<py::dict>();
        if (dict.contains("honor_config"))
            options.honor_config = dict["honor_config"].cast<py::dict>();
        if (dict.contains("mysekai_config"))
            options.mysekai_config = dict["mysekai_config"].cast<py::dict>();
        return options;
    }
#endif
};

// 单个Card推荐结果
struct PyRecommendCard {
    int card_id = 0;
    int character_id = 0;
    int card_rarity_type = 0;
    int attr = 0;
    int total_power = 0;
    int base_power = 0;
    int area_item_bonus_power = 0;
    int character_bonus_power = 0;
    int fixture_bonus_power = 0;
    int gate_bonus_power = 0;
    double event_bonus_rate = 0.0;
    double support_deck_bonus_rate = 0.0;
    int master_rank = 0;
    int level = 0;
    int skill_level = 0;
    double skill_score_up = 0.0;
    int skill_life_recovery = 0;
    bool episode1_read = false;
    bool episode2_read = false;
    bool after_training = false;
    std::string default_image;
    bool has_canvas_bonus = false;

#ifdef SEKAI_DECK_RECOMMEND_PYTHON
    py::dict to_dict() const {
        py::dict result;
        result["card_id"] = card_id;
        result["character_id"] = character_id;
        result["card_rarity_type"] = card_rarity_type;
        result["attr"] = attr;
        result["total_power"] = total_power;
        result["base_power"] = base_power;
        result["area_item_bonus_power"] = area_item_bonus_power;
        result["character_bonus_power"] = character_bonus_power;
        result["fixture_bonus_power"] = fixture_bonus_power;
        result["gate_bonus_power"] = gate_bonus_power;
        result["event_bonus_rate"] = event_bonus_rate;
        result["support_deck_bonus_rate"] = support_deck_bonus_rate;
        result["master_rank"] = master_rank;
        result["level"] = level;
        result["skill_level"] = skill_level;
        result["skill_score_up"] = skill_score_up;
        result["skill_life_recovery"] = skill_life_recovery;
        result["episode1_read"] = episode1_read;
        result["episode2_read"] = episode2_read;
        result["after_training"] = after_training;
        result["default_image"] = default_image;
        result["has_canvas_bonus"] = has_canvas_bonus;
        return result;
    }
    static PyRecommendCard from_dict(const py::dict& dict) {
        PyRecommendCard card;
        card.card_id = dict["card_id"].cast<int>();
        card.character_id = dict.contains("character_id") ? dict["character_id"].cast<int>() : 0;
        card.card_rarity_type = dict.contains("card_rarity_type") ? dict["card_rarity_type"].cast<int>() : 0;
        card.attr = dict.contains("attr") ? dict["attr"].cast<int>() : 0;
        card.total_power = dict["total_power"].cast<int>();
        card.base_power = dict["base_power"].cast<int>();
        card.area_item_bonus_power = dict.contains("area_item_bonus_power") ? dict["area_item_bonus_power"].cast<int>() : 0;
        card.character_bonus_power = dict.contains("character_bonus_power") ? dict["character_bonus_power"].cast<int>() : 0;
        card.fixture_bonus_power = dict.contains("fixture_bonus_power") ? dict["fixture_bonus_power"].cast<int>() : 0;
        card.gate_bonus_power = dict.contains("gate_bonus_power") ? dict["gate_bonus_power"].cast<int>() : 0;
        card.event_bonus_rate = dict["event_bonus_rate"].cast<double>();
        card.support_deck_bonus_rate = dict.contains("support_deck_bonus_rate")
            ? dict["support_deck_bonus_rate"].cast<double>() : 0.0;
        card.master_rank = dict["master_rank"].cast<int>();
        card.level = dict["level"].cast<int>();
        card.skill_level = dict["skill_level"].cast<int>();
        card.skill_score_up = dict["skill_score_up"].cast<double>();
        card.skill_life_recovery = dict["skill_life_recovery"].cast<int>();
        card.episode1_read = dict["episode1_read"].cast<bool>();
        card.episode2_read = dict["episode2_read"].cast<bool>();
        card.after_training = dict["after_training"].cast<bool>();
        card.default_image = dict["default_image"].cast<std::string>();
        card.has_canvas_bonus = dict["has_canvas_bonus"].cast<bool>();
        return card;
    }
#endif
};

struct PyRecommendSupportDeck {
    int character_id = 0;
    int capacity = 0;
    double bonus_rate = 0.0;
    std::vector<PyRecommendCard> cards;

#ifdef SEKAI_DECK_RECOMMEND_PYTHON
    py::dict to_dict() const {
        py::dict result;
        result["character_id"] = character_id;
        result["capacity"] = capacity;
        result["bonus_rate"] = bonus_rate;
        py::list card_list;
        for (const auto& card : cards)
            card_list.append(card.to_dict());
        result["cards"] = card_list;
        return result;
    }
    static PyRecommendSupportDeck from_dict(const py::dict& dict) {
        PyRecommendSupportDeck result;
        result.character_id = dict["character_id"].cast<int>();
        result.capacity = dict["capacity"].cast<int>();
        result.bonus_rate = dict["bonus_rate"].cast<double>();
        for (const auto& item : dict["cards"].cast<py::list>())
            result.cards.push_back(PyRecommendCard::from_dict(item.cast<py::dict>()));
        return result;
    }
#endif
};

// 单个Deck推荐结果
struct PyRecommendDeck {
    int score = 0;
    int live_score = 0;
    int mysekai_event_point = 0;
    int total_power = 0;
    int base_power = 0;
    int area_item_bonus_power = 0;
    int character_bonus_power = 0;
    int honor_bonus_power = 0;
    int fixture_bonus_power = 0;
    int gate_bonus_power = 0;
    double event_bonus_rate = 0.0;
    double support_deck_bonus_rate = 0.0;
    double multi_live_score_up = 0.0;
    std::vector<PyRecommendCard> cards;
    std::optional<PyRecommendSupportDeck> wl_sub_deck;
    double event_diff_attr_bonus_rate = 0.0;
    double event_shuffle_unit_bonus_rate = 0.0;
    // 找出这一队的算法，按请求里给出的算法顺序排列
    std::vector<std::string> algorithms;
    // 全 PERFECT 时 score、live_score 的区间和上限来源（skill_order 最优技能顺序、micro 微操），烤森组卡没有
    std::optional<int> score_min;
    std::optional<int> score_max;
    std::optional<std::string> score_max_source;
    std::optional<int> live_score_min;
    std::optional<int> live_score_max;
    std::optional<std::string> live_score_max_source;

#ifdef SEKAI_DECK_RECOMMEND_PYTHON
    py::dict to_dict() const {
        py::dict result;
        result["score"] = score;
        result["live_score"] = live_score;
        if (score_min.has_value()) {
            result["score_min"] = *score_min;
            result["score_max"] = *score_max;
            result["score_max_source"] = score_max_source.has_value() ? py::object(py::str(*score_max_source)) : py::none();
            result["live_score_min"] = *live_score_min;
            result["live_score_max"] = *live_score_max;
            result["live_score_max_source"] = live_score_max_source.has_value()
                ? py::object(py::str(*live_score_max_source)) : py::none();
        }
        result["mysekai_event_point"] = mysekai_event_point;
        result["total_power"] = total_power;
        result["base_power"] = base_power;
        result["area_item_bonus_power"] = area_item_bonus_power;
        result["character_bonus_power"] = character_bonus_power;
        result["honor_bonus_power"] = honor_bonus_power;
        result["fixture_bonus_power"] = fixture_bonus_power;
        result["gate_bonus_power"] = gate_bonus_power;
        result["event_bonus_rate"] = event_bonus_rate;
        result["support_deck_bonus_rate"] = support_deck_bonus_rate;
        result["multi_live_score_up"] = multi_live_score_up;
        result["algorithms"] = algorithms;
        result["event_diff_attr_bonus_rate"] = event_diff_attr_bonus_rate;
        result["event_shuffle_unit_bonus_rate"] = event_shuffle_unit_bonus_rate;

        py::list card_list;
        for (const auto& card : cards) {
            card_list.append(card.to_dict());
        }
        result["cards"] = card_list;
        if (wl_sub_deck.has_value())
            result["wl_sub_deck"] = wl_sub_deck->to_dict();

        return result;
    }
    static PyRecommendDeck from_dict(const py::dict& dict) {
        PyRecommendDeck deck;
        deck.score = dict["score"].cast<int>();
        deck.live_score = dict["live_score"].cast<int>();
        deck.mysekai_event_point = dict["mysekai_event_point"].cast<int>();
        deck.total_power = dict["total_power"].cast<int>();
        deck.base_power = dict["base_power"].cast<int>();
        deck.area_item_bonus_power = dict["area_item_bonus_power"].cast<int>();
        deck.character_bonus_power = dict["character_bonus_power"].cast<int>();
        deck.honor_bonus_power = dict["honor_bonus_power"].cast<int>();
        deck.fixture_bonus_power = dict["fixture_bonus_power"].cast<int>();
        deck.gate_bonus_power = dict["gate_bonus_power"].cast<int>();
        deck.event_bonus_rate = dict["event_bonus_rate"].cast<double>();
        deck.support_deck_bonus_rate = dict["support_deck_bonus_rate"].cast<double>();
        deck.multi_live_score_up = dict["multi_live_score_up"].cast<double>();
        deck.algorithms = dict["algorithms"].cast<std::vector<std::string>>();
        deck.event_diff_attr_bonus_rate = dict.contains("event_diff_attr_bonus_rate")
            ? dict["event_diff_attr_bonus_rate"].cast<double>() : 0.0;
        deck.event_shuffle_unit_bonus_rate = dict.contains("event_shuffle_unit_bonus_rate")
            ? dict["event_shuffle_unit_bonus_rate"].cast<double>() : 0.0;
        if (dict.contains("score_min") && !dict["score_min"].is_none()) {
            deck.score_min = dict["score_min"].cast<int>();
            deck.score_max = dict["score_max"].cast<int>();
            if (!dict["score_max_source"].is_none())
                deck.score_max_source = dict["score_max_source"].cast<std::string>();
            deck.live_score_min = dict["live_score_min"].cast<int>();
            deck.live_score_max = dict["live_score_max"].cast<int>();
            if (!dict["live_score_max_source"].is_none())
                deck.live_score_max_source = dict["live_score_max_source"].cast<std::string>();
        }

        auto card_list = dict["cards"].cast<py::list>();
        for (const auto& item : card_list) {
            deck.cards.push_back(PyRecommendCard::from_dict(item.cast<py::dict>()));
        }
        if (dict.contains("wl_sub_deck") && !dict["wl_sub_deck"].is_none())
            deck.wl_sub_deck = PyRecommendSupportDeck::from_dict(
                dict["wl_sub_deck"].cast<py::dict>()
            );
        
        return deck;
    }
#endif
};

// 返回python的推荐结果
struct PyDeckRecommendResult {
    std::vector<PyRecommendDeck> decks;
    // 引擎侧总耗时（毫秒），含用户数据解析、卡牌详情预计算与结果搜索
    double total_ms = 0;
    // 各算法的搜索耗时（毫秒）；并行运行组合算法时相加会超过 total_ms
    std::map<std::string, double> algorithm_ms;

#ifdef SEKAI_DECK_RECOMMEND_PYTHON
    py::dict to_dict() const {
        py::dict result;
        py::list deck_list;
        for (const auto& deck : decks) {
            deck_list.append(deck.to_dict());
        }
        result["decks"] = deck_list;
        result["total_ms"] = total_ms;
        result["algorithm_ms"] = algorithm_ms;
        return result;
    }
    static PyDeckRecommendResult from_dict(const py::dict& dict) {
        PyDeckRecommendResult result;
        auto deck_list = dict["decks"].cast<py::list>();
        for (const auto& item : deck_list) {
            result.decks.push_back(PyRecommendDeck::from_dict(item.cast<py::dict>()));
        }
        result.total_ms = dict["total_ms"].cast<double>();
        result.algorithm_ms = dict["algorithm_ms"].cast<std::map<std::string, double>>();
        return result;
    }
#endif
};

// 推荐主类
class SekaiDeckRecommend {

    std::map<Region, std::shared_ptr<MasterData>> region_masterdata;
    std::map<Region, std::shared_ptr<MusicMetas>> region_musicmetas;
    // 谱面计分规则（rules.pb），有它和请求的谱面时分数上限按微操算
    std::map<Region, std::shared_ptr<const MusicRules>> region_music_rules;

    struct DeckRecommendOptions {
        int liveType = 0;
        int eventId = 0;
        int worldBloomCharacterId = 0;
        int challengeLiveCharacterId = 0;
        DeckRecommendConfig config = {};
        DataProvider dataProvider = {};
    };
    
    DeckRecommendOptions construct_options_from_py(const PyDeckRecommendOptions& pyoptions) const {
        DeckRecommendOptions options = {};

        // region
        if (!pyoptions.region.has_value())
            throw std::invalid_argument("region is required.");
        if (!REGION_ENUM_MAP.count(pyoptions.region.value()))
            throw std::invalid_argument("Invalid region: " + pyoptions.region.value());
        Region region = REGION_ENUM_MAP.at(pyoptions.region.value());

        // user data
        auto userdata = std::make_shared<UserData>();
        if (pyoptions.user_data.has_value()) {
#ifdef SEKAI_DECK_RECOMMEND_PYTHON
            // Python caller may reuse DeckRecommendUserData across calls. Copy once at
            // the request boundary, then apply all explicit overrides directly to it.
            userdata = std::make_shared<UserData>(*pyoptions.user_data.value().user_data);
#else
            // Native JSON constructs a fresh UserData for every request.
            userdata = pyoptions.user_data.value().user_data;
#endif
        }
        else if (pyoptions.user_data_file_path.has_value())
            userdata->loadFromFile(pyoptions.user_data_file_path.value());
        else if (pyoptions.user_data_str.has_value()) 
            userdata->loadFromString(pyoptions.user_data_str.value());
        else 
            throw std::invalid_argument("Either user_data / user_data_file_path / user_data_str is required.");

        // region master data and music metas
        if (!region_masterdata.count(region))
            throw std::invalid_argument("Master data not found for region: " + pyoptions.region.value());
        auto masterdata = region_masterdata.at(region);

        if (!region_musicmetas.count(region))
            throw std::invalid_argument("Music metas not found for region: " + pyoptions.region.value());
        auto musicmetas = region_musicmetas.at(region);

        // dataProvider
        options.dataProvider = DataProvider{
            region,
            masterdata,
            userdata,
            musicmetas
        };

        // liveType
        bool is_mysekai = false;
        if (!pyoptions.live_type.has_value())
            throw std::invalid_argument("live_type is required.");
        if (!VALID_LIVE_TYPES.count(pyoptions.live_type.value()))
            throw std::invalid_argument("Invalid live type: " + pyoptions.live_type.value());
        if (pyoptions.live_type.value() == "mysekai") {
            is_mysekai = true;
            options.liveType = mapEnum(EnumMap::liveType, "multi");
        }
        else
            options.liveType = mapEnum(EnumMap::liveType, pyoptions.live_type.value());
        bool is_challenge_live = Enums::LiveType::isChallenge(options.liveType);
        
        // eventId
        if (pyoptions.event_me_unit.has_value()) {
            if (is_challenge_live || pyoptions.event_id.has_value()
                || pyoptions.event_attr.has_value() || pyoptions.event_unit.has_value()
                || pyoptions.world_bloom_event_turn.has_value()
                || pyoptions.world_bloom_event_group.has_value()
                || pyoptions.world_bloom_character_id.has_value()
                || pyoptions.event_type.value_or("marathon") != "marathon")
                throw std::invalid_argument("event_me_unit requires a marathon simulation without other event selectors.");
            if (!VALID_UNIT_TYPES.count(pyoptions.event_me_unit.value()))
                throw std::invalid_argument("Invalid memory event unit: " + pyoptions.event_me_unit.value());
            options.eventId = options.dataProvider.masterData->getMemoryEventFakeEventId(
                mapEnum(EnumMap::unit, pyoptions.event_me_unit.value())
            );
        }
        else if (pyoptions.event_id.has_value()) {
            if (is_challenge_live)
                throw std::invalid_argument("event_id is not valid for challenge live.");
            options.eventId = pyoptions.event_id.value();
            findOrThrow(options.dataProvider.masterData->events, [&](const Event& it) {
                return it.id == options.eventId;
            }, "Event not found for eventId: " + std::to_string(options.eventId));
        }
        else {
            if (!is_challenge_live) {
                // 活动类型，没有指定则默认马拉松
                auto event_type = pyoptions.event_type.value_or("marathon");
                if (!VALID_EVENT_TYPES.count(event_type))
                    throw std::invalid_argument("Invalid event type: " + event_type);    
                auto event_type_enum = mapEnum(EnumMap::eventType, event_type);
                
                if (pyoptions.world_bloom_event_turn.has_value()) {
                    // liveType非挑战，没有传入eventId时，首先尝试模拟WL组卡
                    int turn = pyoptions.world_bloom_event_turn.value();
                    if (turn < 1 || turn > 3)
                        throw std::invalid_argument("Invalid world bloom event turn: " + std::to_string(turn));
                    if (turn == 3) {
                        if (!pyoptions.world_bloom_event_group.has_value())
                            throw std::invalid_argument("world_bloom_event_group is required for WL3 fake event.");
                        int group = pyoptions.world_bloom_event_group.value();
                        if (group < 1 || group > 5)
                            throw std::invalid_argument("Invalid world bloom event group: " + std::to_string(group));
                        options.eventId = options.dataProvider.masterData->getWorldBloomFakeEventId(turn, group);
                    } else {
                        if (!pyoptions.event_unit.has_value())
                            throw std::invalid_argument("event_unit is required for world bloom fake event.");
                        if (!VALID_UNIT_TYPES.count(pyoptions.event_unit.value()))
                            throw std::invalid_argument("Invalid event unit: " + pyoptions.event_unit.value());
                        auto unit = mapEnum(EnumMap::unit, pyoptions.event_unit.value());
                        options.eventId = options.dataProvider.masterData->getWorldBloomFakeEventId(turn, unit);
                    }

                } else if (pyoptions.event_attr.has_value() || pyoptions.event_unit.has_value()) {
                    // 然后尝试指定团+颜色组卡
                    if (!pyoptions.event_attr.has_value() || !pyoptions.event_unit.has_value())
                        throw std::invalid_argument("event_attr and event_unit must be specified together.");
                    if (!VALID_EVENT_ATTRS.count(pyoptions.event_attr.value()))
                        throw std::invalid_argument("Invalid event attr: " + pyoptions.event_attr.value());
                    if (!VALID_UNIT_TYPES.count(pyoptions.event_unit.value()))
                        throw std::invalid_argument("Invalid event unit: " + pyoptions.event_unit.value());
                    auto unit = mapEnum(EnumMap::unit, pyoptions.event_unit.value());
                    auto attr = mapEnum(EnumMap::attr, pyoptions.event_attr.value());
                    options.eventId = options.dataProvider.masterData->getUnitAttrFakeEventId(event_type_enum, unit, attr);

                } else {
                    // 最后无活动组卡
                    options.eventId = options.dataProvider.masterData->getNoEventFakeEventId(event_type_enum);
                }
            } else {
                options.eventId = 0;    
            }
        }

        // challengeLiveCharacterId
        if (pyoptions.challenge_live_character_id.has_value()) {
            options.challengeLiveCharacterId = pyoptions.challenge_live_character_id.value();
            if (options.challengeLiveCharacterId < 1 || options.challengeLiveCharacterId > 26)
                throw std::invalid_argument("Invalid challenge character ID: " + std::to_string(options.challengeLiveCharacterId));
        }
        else {
            if (is_challenge_live)
                throw std::invalid_argument("challenge_live_character_id is required for challenge live.");
        }

        // worldBloomCharacterId
        if (pyoptions.world_bloom_character_id.has_value()) {
            options.worldBloomCharacterId = pyoptions.world_bloom_character_id.value();
            if (options.worldBloomCharacterId < 1 || options.worldBloomCharacterId > 26)
                throw std::invalid_argument("Invalid world bloom character ID: " + std::to_string(options.worldBloomCharacterId));
            findOrThrow(options.dataProvider.masterData->worldBlooms, [&](const WorldBloom& it) {
                return it.eventId == options.eventId && it.gameCharacterId == options.worldBloomCharacterId;
            }, "World bloom chapter not found for eventId: " + std::to_string(options.eventId) + ", characterId: " + std::to_string(options.worldBloomCharacterId));
        }

        // config
        {
            auto config = DeckRecommendConfig();

            // target
            if (is_mysekai) {
                // 虽然传参的时候用live类型，但是暂时用target标记Mysekai组卡
                config.target = RecommendTarget::Mysekai;
            } else {
                std::string target = pyoptions.target.value_or(DEFAULT_TARGET);
                if (!VALID_TARGETS.count(target))
                    throw std::invalid_argument("Invalid target: " + target);
                if (target == "score")
                    config.target = RecommendTarget::Score;
                else if (target == "skill")
                    config.target = RecommendTarget::Skill;
                else if (target == "power")
                    config.target = RecommendTarget::Power;
                else if (target == "bonus")
                    config.target = RecommendTarget::Bonus;
            }

            if (config.target == RecommendTarget::Bonus &&
                !pyoptions.event_id.has_value() &&
                !pyoptions.event_me_unit.has_value() &&
                !pyoptions.world_bloom_event_turn.has_value() &&
                !pyoptions.event_attr.has_value() &&
                !pyoptions.event_unit.has_value()) {
                throw std::invalid_argument(
                    "event_id or simulated event is required for bonus target."
                );
            }

            // bonus list for target == bonus
            if (pyoptions.target_bonus_list.value_or(std::vector<int>{}).size()) {
                if (config.target != RecommendTarget::Bonus)
                    throw std::invalid_argument("target_bonus_list is only valid for bonus target.");
                config.bonusList = pyoptions.target_bonus_list.value();
            } else {
                if (config.target == RecommendTarget::Bonus)
                    throw std::invalid_argument("target_bonus_list is required for bonus target.");
                config.bonusList = {};
            }

            // algorithm
            config.algorithm = parseAlgorithm(pyoptions.algorithm.value_or(DEFAULT_ALGORITHM));

            // algorithms（组合算法，非空时忽略 algorithm）
            if (pyoptions.algorithms.has_value()) {
                for (const auto& name : pyoptions.algorithms.value()) {
                    auto parsed = parseAlgorithm(name);
                    if (std::find(config.algorithms.begin(), config.algorithms.end(), parsed)
                        != config.algorithms.end())
                        throw std::invalid_argument("Duplicated algorithm: " + name);
                    config.algorithms.push_back(parsed);
                }
                if (config.algorithms.empty())
                    throw std::invalid_argument("algorithms must not be empty.");
            }
            if (pyoptions.parallel_algorithms.has_value())
                config.parallelAlgorithms = pyoptions.parallel_algorithms.value();

            // filter other unit
            if (pyoptions.filter_other_unit.has_value()) {
                config.filterOtherUnit = pyoptions.filter_other_unit.value();
            }
            else {
                config.filterOtherUnit = false;
            }

            // music
            if (!pyoptions.music_id.has_value())
                throw std::invalid_argument("music_id is required.");
            if (!pyoptions.music_diff.has_value())
                throw std::invalid_argument("music_diff is required.");
            config.musicId = pyoptions.music_id.value();
            if (!VALID_MUSIC_DIFFS.count(pyoptions.music_diff.value()))
                throw std::invalid_argument("Invalid music difficulty: " + pyoptions.music_diff.value());
            config.musicDiff = mapEnum(EnumMap::musicDifficulty, pyoptions.music_diff.value());
            findOrThrow(options.dataProvider.musicMetas->metas, [&](const MusicMeta& it) {
                return it.music_id == config.musicId && it.difficulty == config.musicDiff;
            }, "Music meta not found for musicId: " + std::to_string(config.musicId) + ", difficulty: " + pyoptions.music_diff.value());
            
            // limit
            if (pyoptions.limit.has_value()) {
                config.limit = pyoptions.limit.value();
                if (config.limit < 1)
                    throw std::invalid_argument("Invalid limit: " + std::to_string(config.limit));
            }
            else {
                config.limit = 10;
            }

            // member
            if (pyoptions.member.has_value()) {
                config.member = pyoptions.member.value();
                if (config.member < 2 || config.member > 5)
                    throw std::invalid_argument("Invalid member count: " + std::to_string(config.member));
            }
            else {
                config.member = is_challenge_live
                    ? DeckService(options.dataProvider).getChallengeLiveMemberCount(options.challengeLiveCharacterId)
                    : 5;
            }

            // fixed cards
            if (pyoptions.fixed_cards.has_value()) {
                auto fixed_cards = pyoptions.fixed_cards.value();
                if (int(fixed_cards.size()) > config.member)
                    throw std::invalid_argument("Fixed cards size exceeds member count.");
                for (const auto& card_id : fixed_cards) {
                    findOrThrow(options.dataProvider.masterData->cards, [&](const Card& it) {
                        return it.id == card_id;
                    }, "Invalid fixed card ID: " + std::to_string(card_id));
                }
                config.fixedCards = fixed_cards;
            }

            // fixed characters
            if (pyoptions.fixed_characters.has_value()) {
                auto fixed_characters = pyoptions.fixed_characters.value();
                if (int(fixed_characters.size()) > config.member)
                    throw std::invalid_argument("Fixed characters size exceeds member count.");
                if (config.fixedCards.size()) 
                    throw std::invalid_argument("fixed_characters and fixed_cards cannot be used together.");
                if (is_challenge_live)
                    throw std::invalid_argument("fixed_characters is not valid for challenge live.");
                for (const auto& character_id : fixed_characters) {
                    if (character_id < 1 || character_id > 26)
                        throw std::invalid_argument("Invalid fixed character ID: " + std::to_string(character_id));
                }
                if (std::set<int>(fixed_characters.begin(), fixed_characters.end()).size() !=
                    fixed_characters.size()) {
                    throw std::invalid_argument("fixed_characters contains duplicate character IDs.");
                }
                config.fixedCharacters = fixed_characters;
            }

            // 全当期
            config.ownAllBonusCards = pyoptions.own_all_bonus_cards.value_or(false);
            if (pyoptions.bonus_card_unit.has_value()) {
                if (!VALID_UNIT_TYPES.count(pyoptions.bonus_card_unit.value()))
                    throw std::invalid_argument("Invalid bonus card unit: " + pyoptions.bonus_card_unit.value());
                config.bonusCardUnit = mapEnum(EnumMap::unit, pyoptions.bonus_card_unit.value());
            }
            if (pyoptions.bonus_card_attr.has_value()) {
                if (!VALID_EVENT_ATTRS.count(pyoptions.bonus_card_attr.value()))
                    throw std::invalid_argument("Invalid bonus card attr: " + pyoptions.bonus_card_attr.value());
                config.bonusCardAttr = mapEnum(EnumMap::attr, pyoptions.bonus_card_attr.value());
            }
            if (pyoptions.bonus_card_config.has_value()) {
                const auto& bonus = pyoptions.bonus_card_config.value();
                if (bonus.disable.has_value())
                    config.bonusCardConfig.disable = bonus.disable.value();
                if (bonus.level_max.has_value())
                    config.bonusCardConfig.rankMax = bonus.level_max.value();
                if (bonus.episode_read.has_value())
                    config.bonusCardConfig.episodeRead = bonus.episode_read.value();
                if (bonus.canvas.has_value())
                    config.bonusCardConfig.canvas = bonus.canvas.value();
                if (bonus.master_rank.has_value())
                    config.bonusCardConfig.masterRank = bonus.master_rank.value();
                if (bonus.skill_level.has_value())
                    config.bonusCardConfig.skillLevel = bonus.skill_level.value();
            }

            // skill reference choose strategy
            std::string skill_reference_choose_strategy = pyoptions.skill_reference_choose_strategy.value_or(DEFAULT_SKILL_REFERENCE_CHOOSE_STRATEGY);
            if (!VALID_SKILL_REFERENCE_CHOOSE_STRATEGIES.count(skill_reference_choose_strategy))
                throw std::invalid_argument("Invalid skill reference choose strategy: " + skill_reference_choose_strategy);
            if (skill_reference_choose_strategy == "average")
                config.skillReferenceChooseStrategy = SkillReferenceChooseStrategy::Average;
            else if (skill_reference_choose_strategy == "max")
                config.skillReferenceChooseStrategy = SkillReferenceChooseStrategy::Max;
            else if (skill_reference_choose_strategy == "min")
                config.skillReferenceChooseStrategy = SkillReferenceChooseStrategy::Min;

            // keep after training state
            if (pyoptions.keep_after_training_state.has_value()) {
                config.keepAfterTrainingState = pyoptions.keep_after_training_state.value();
            }

            if (pyoptions.multi_unit_bonus_evaluation.has_value()) {
                const auto& mode = pyoptions.multi_unit_bonus_evaluation.value();
                if (mode == "force_on")
                    config.multiUnitBonusEvaluation = MultiUnitBonusEvaluation::ForceOn;
                else if (mode == "force_off")
                    config.multiUnitBonusEvaluation = MultiUnitBonusEvaluation::ForceOff;
                else if (mode != "by_deck")
                    throw std::invalid_argument("Invalid multi unit bonus evaluation: " + mode);
            }

            // multi live teammate score up
            if (pyoptions.multi_live_teammate_score_up.has_value()) {
                config.multiTeammateScoreUp = pyoptions.multi_live_teammate_score_up.value();
                if (!Enums::LiveType::isMulti(options.liveType))
                    throw std::invalid_argument("multi_live_teammate_score_up is only valid for multi live.");
                if (config.multiTeammateScoreUp < 0 || config.multiTeammateScoreUp > 1000)
                    throw std::invalid_argument("Invalid multi live teammate score up: " + std::to_string(config.multiTeammateScoreUp.value()));
            }

            // multi live teammate power
            if (pyoptions.multi_live_teammate_power.has_value()) {
                config.multiTeammatePower = pyoptions.multi_live_teammate_power.value();
                if (!Enums::LiveType::isMulti(options.liveType))
                    throw std::invalid_argument("multi_live_teammate_power is only valid for multi live.");
                if (config.multiTeammatePower < 0 || config.multiTeammatePower > 10000000)
                    throw std::invalid_argument("Invalid multi live teammate power: " + std::to_string(config.multiTeammatePower.value()));
            }

            // best skill as leader
            if (pyoptions.best_skill_as_leader.has_value()) {
                config.bestSkillAsLeader = pyoptions.best_skill_as_leader.value();
            }

            // multi live score up lower bound
            if (pyoptions.multi_live_score_up_lower_bound.has_value()) {
                if (!Enums::LiveType::isMulti(options.liveType))
                    throw std::invalid_argument("multi_live_score_up_lower_bound is only valid for multi live.");
                config.multiScoreUpLowerBound = pyoptions.multi_live_score_up_lower_bound.value();
            }

            // skill order choose strategy
            std::string skill_order_choose_strategy = pyoptions.skill_order_choose_strategy.value_or(DEFAULT_SKILL_ORDER_CHOOSE_STRATEGY);
            if (!VALID_SKILL_ORDER_CHOOSE_STRATEGIES.count(skill_order_choose_strategy))
                throw std::invalid_argument("Invalid skill order choose strategy: " + skill_order_choose_strategy);
            if (skill_order_choose_strategy == "average")
                config.liveSkillOrder = LiveSkillOrder::average;
            else if (skill_order_choose_strategy == "max")
                config.liveSkillOrder = LiveSkillOrder::best;
            else if (skill_order_choose_strategy == "min")
                config.liveSkillOrder = LiveSkillOrder::worst;
            else if (skill_order_choose_strategy == "specific")
                config.liveSkillOrder = LiveSkillOrder::specific;

            // specific skill order
            if (pyoptions.specific_skill_order.has_value()) {
                if (skill_order_choose_strategy != "specific")
                    throw std::invalid_argument("specific_skill_order is only valid when skill_order_choose_strategy is specific.");
                auto specific_skill_order = pyoptions.specific_skill_order.value();
                if (int(specific_skill_order.size()) != config.member)
                    throw std::invalid_argument("specific_skill_order size must equal to member count.");
                for (const auto& skill_index : specific_skill_order) {
                    if (skill_index < 0 || skill_index >= config.member)
                        throw std::invalid_argument("Invalid specific skill order index: " + std::to_string(skill_index));
                }
                config.specificSkillOrder = specific_skill_order;
            } else {
                if (skill_order_choose_strategy == "specific")
                    throw std::invalid_argument("specific_skill_order is required when skill_order_choose_strategy is specific.");
            }

            // timeout
            if (pyoptions.timeout_ms.has_value()) {
                config.timeout_ms = pyoptions.timeout_ms.value();
                if (config.timeout_ms < 0)
                    throw std::invalid_argument("Invalid timeout: " + std::to_string(config.timeout_ms));
            }

            // card config
            auto card_config_map = std::map<std::string, std::optional<PyCardConfig>>{
                {"rarity_1", pyoptions.rarity_1_config},
                {"rarity_2", pyoptions.rarity_2_config},
                {"rarity_3", pyoptions.rarity_3_config},
                {"rarity_birthday", pyoptions.rarity_birthday_config},
                {"rarity_4", pyoptions.rarity_4_config}
            };
            for (const auto& [key, value] : card_config_map) {
                auto card_config = CardConfig();
                if (value.has_value()) {
                    if (value->disable.has_value())
                        card_config.disable = value->disable.value();
                    if (value->level_max.has_value())
                        card_config.rankMax = value->level_max.value();
                    if (value->episode_read.has_value())
                        card_config.episodeRead = value->episode_read.value();
                    if (value->canvas.has_value())
                        card_config.canvas = value->canvas.value();
                    if (value->master_rank.has_value())
                        card_config.masterRank = value->master_rank.value();
                    if (value->skill_level.has_value())
                        card_config.skillLevel = value->skill_level.value();
                }
                config.cardConfig[mapEnum(EnumMap::cardRarityType, key)] = card_config;
            }

            // single card config
            if (pyoptions.single_card_configs.has_value()) {
                for (const auto& card_config : pyoptions.single_card_configs.value()) {
                    auto cfg = CardConfig();
                    if (card_config.disable.has_value())
                        cfg.disable = card_config.disable.value();
                    if (card_config.level_max.has_value())
                        cfg.rankMax = card_config.level_max.value();
                    if (card_config.episode_read.has_value())
                        cfg.episodeRead = card_config.episode_read.value();
                    if (card_config.canvas.has_value())
                        cfg.canvas = card_config.canvas.value();
                    if (card_config.master_rank.has_value())
                        cfg.masterRank = card_config.master_rank.value();
                    if (card_config.skill_level.has_value())
                        cfg.skillLevel = card_config.skill_level.value();
                    if (card_config.skill_form.has_value()) {
                        const auto& form = card_config.skill_form.value();
                        if (form != "before_training" && form != "after_training")
                            throw std::invalid_argument("Invalid card skill form: " + form);
                        cfg.skillAfterTraining = form == "after_training";
                    }
                    config.singleCardConfig[card_config.card_id] = cfg;
                }
            }

            const auto usesAlgorithm = [&config](RecommendAlgorithm it) {
                return config.algorithms.empty()
                    ? config.algorithm == it
                    : std::find(config.algorithms.begin(), config.algorithms.end(), it)
                        != config.algorithms.end();
            };

            // ga config
            if (usesAlgorithm(RecommendAlgorithm::GA) && pyoptions.ga_options.has_value()) {
                auto ga_options = pyoptions.ga_options.value();

                if (ga_options.seed.has_value())
                    config.gaSeed = ga_options.seed.value();
                
                if (ga_options.debug.has_value())
                    config.gaDebug = ga_options.debug.value();

                if (ga_options.max_iter.has_value())
                    config.gaMaxIter = ga_options.max_iter.value();
                if (config.gaMaxIter < 1)
                    throw std::invalid_argument("Invalid ga max iter: " + std::to_string(config.gaMaxIter));

                if (ga_options.max_no_improve_iter.has_value())
                    config.gaMaxIterNoImprove = ga_options.max_no_improve_iter.value();
                if (config.gaMaxIterNoImprove < 1)
                    throw std::invalid_argument("Invalid ga max no improve iter: " + std::to_string(config.gaMaxIterNoImprove));

                if (ga_options.pop_size.has_value())
                    config.gaPopSize = ga_options.pop_size.value();
                if (config.gaPopSize < 1)
                    throw std::invalid_argument("Invalid ga pop size: " + std::to_string(config.gaPopSize));

                if (ga_options.parent_size.has_value())
                    config.gaParentSize = ga_options.parent_size.value();
                if (config.gaParentSize < 1 || config.gaParentSize > config.gaPopSize)
                    throw std::invalid_argument("Invalid ga parent size: " + std::to_string(config.gaParentSize));

                if (ga_options.elite_size.has_value())
                    config.gaEliteSize = ga_options.elite_size.value();
                if (config.gaEliteSize < 0 || config.gaEliteSize > config.gaPopSize)
                    throw std::invalid_argument("Invalid ga elite size: " + std::to_string(config.gaEliteSize));

                if (ga_options.crossover_rate.has_value())
                    config.gaCrossoverRate = ga_options.crossover_rate.value();
                if (config.gaCrossoverRate < 0 || config.gaCrossoverRate > 1)
                    throw std::invalid_argument("Invalid ga crossover rate: " + std::to_string(config.gaCrossoverRate));

                if (ga_options.base_mutation_rate.has_value())
                    config.gaBaseMutationRate = ga_options.base_mutation_rate.value();
                if (config.gaBaseMutationRate < 0 || config.gaBaseMutationRate > 1)
                    throw std::invalid_argument("Invalid ga base mutation rate: " + std::to_string(config.gaBaseMutationRate));

                if (ga_options.no_improve_iter_to_mutation_rate.has_value())
                    config.gaNoImproveIterToMutationRate = ga_options.no_improve_iter_to_mutation_rate.value();
            }

            std::optional<AreaItemSimulationConfig> areaItemConfig;
            std::optional<CharacterRankSimulationConfig> characterRankConfig;
            std::optional<HonorSimulationConfig> honorConfig;
            std::optional<MysekaiSimulationConfig> mysekaiConfig;
#ifdef SEKAI_DECK_RECOMMEND_PYTHON
            if (pyoptions.area_item_config.has_value())
                areaItemConfig = areaItemConfigFromJson(
                    jsonFromPyObject(pyoptions.area_item_config.value())
                );
            if (pyoptions.character_rank_config.has_value())
                characterRankConfig = characterRankConfigFromJson(
                    jsonFromPyObject(pyoptions.character_rank_config.value())
                );
            if (pyoptions.honor_config.has_value())
                honorConfig = honorConfigFromJson(
                    jsonFromPyObject(pyoptions.honor_config.value())
                );
            if (pyoptions.mysekai_config.has_value())
                mysekaiConfig = mysekaiConfigFromJson(
                    jsonFromPyObject(pyoptions.mysekai_config.value())
                );
#else
            if (pyoptions.area_item_config.has_value())
                areaItemConfig = areaItemConfigFromJson(*pyoptions.area_item_config);
            if (pyoptions.character_rank_config.has_value())
                characterRankConfig = characterRankConfigFromJson(*pyoptions.character_rank_config);
            if (pyoptions.honor_config.has_value())
                honorConfig = honorConfigFromJson(*pyoptions.honor_config);
            if (pyoptions.mysekai_config.has_value())
                mysekaiConfig = mysekaiConfigFromJson(*pyoptions.mysekai_config);
#endif
            applyUserDataOverrides(
                *options.dataProvider.userData,
                *options.dataProvider.masterData,
                areaItemConfig,
                characterRankConfig,
                honorConfig,
                mysekaiConfig
            );
            options.config = config;
        }
        return options;
    }

    PyDeckRecommendResult construct_result_to_py(
        const RecommendResult& result,
        const std::vector<RecommendAlgorithm>& requestedAlgorithms
    ) const {
        auto ret = PyDeckRecommendResult();
        for (const auto algorithm : requestedAlgorithms) {
            long long ns = result.algorithmNs[int(algorithm)];
            ret.algorithm_ms[ALGORITHM_NAME_MAP.at(algorithm)] = double(ns) / 1e6;
        }
        for (const auto& deck : result.decks) {
            auto py_deck = PyRecommendDeck();
            py_deck.score = deck.score;
            py_deck.live_score = deck.liveScore;
            py_deck.mysekai_event_point = deck.mysekaiEventPoint;
            py_deck.total_power = deck.power.total;
            py_deck.base_power = deck.power.base;
            py_deck.area_item_bonus_power = deck.power.areaItemBonus;
            py_deck.character_bonus_power = deck.power.characterBonus;
            py_deck.honor_bonus_power = deck.power.honorBonus;
            py_deck.fixture_bonus_power = deck.power.fixtureBonus;
            py_deck.gate_bonus_power = deck.power.gateBonus;
            py_deck.event_bonus_rate = deck.eventBonus.value_or(0);
            py_deck.support_deck_bonus_rate = deck.supportDeckBonus.value_or(0);
            py_deck.multi_live_score_up = deck.multiLiveScoreUp;
            if (deck.eventBonusDetail.has_value()) {
                py_deck.event_diff_attr_bonus_rate = deck.eventBonusDetail->diffAttrBonus;
                py_deck.event_shuffle_unit_bonus_rate = deck.eventBonusDetail->shuffleUnitBonus;
            }
            // 按请求给出的算法顺序列出找到这一队的算法
            for (const auto algorithm : requestedAlgorithms)
                if (deck.algorithmMask & recommendAlgorithmBit(algorithm))
                    py_deck.algorithms.push_back(ALGORITHM_NAME_MAP.at(algorithm));

            for (const auto& card : deck.cards) {
                auto py_card = PyRecommendCard();
                py_card.card_id = card.cardId;
                py_card.character_id = card.characterId;
                py_card.card_rarity_type = card.cardRarityType;
                py_card.attr = card.attr;
                py_card.total_power = card.power.total;
                py_card.base_power = card.power.base;
                py_card.area_item_bonus_power = card.power.areaItemBonus;
                py_card.character_bonus_power = card.power.characterBonus;
                py_card.fixture_bonus_power = card.power.fixtureBonus;
                py_card.gate_bonus_power = card.power.gateBonus;
                py_card.event_bonus_rate = card.eventBonus.value_or(0);
                py_card.support_deck_bonus_rate = card.supportDeckBonus;
                py_card.master_rank = card.masterRank;
                py_card.level = card.level;
                py_card.skill_level = card.skillLevel;
                py_card.skill_score_up = card.skill.scoreUp;
                py_card.skill_life_recovery = card.skill.lifeRecovery;
                py_card.episode1_read = card.episode1Read;
                py_card.episode2_read = card.episode2Read;
                py_card.after_training = card.afterTraining;
                py_card.default_image = mappedEnumToString(EnumMap::defaultImage, card.defaultImage);
                py_card.has_canvas_bonus = card.hasCanvasBonus;
                py_deck.cards.push_back(py_card);
            }

            if (deck.supportDeck.has_value()) {
                PyRecommendSupportDeck py_support;
                py_support.character_id = deck.supportDeck->characterId;
                py_support.capacity = deck.supportDeck->capacity;
                py_support.bonus_rate = deck.supportDeck->bonus;
                for (const auto& card : deck.supportDeck->cards) {
                    PyRecommendCard py_card;
                    py_card.card_id = card.cardId;
                    py_card.character_id = card.characterId;
                    py_card.card_rarity_type = card.cardRarityType;
                    py_card.attr = card.attr;
                    py_card.total_power = card.totalPower;
                    py_card.base_power = card.basePower;
                    py_card.area_item_bonus_power = card.areaItemBonusPower;
                    py_card.character_bonus_power = card.characterBonusPower;
                    py_card.fixture_bonus_power = card.fixtureBonusPower;
                    py_card.gate_bonus_power = card.gateBonusPower;
                    py_card.event_bonus_rate = card.eventBonus;
                    py_card.support_deck_bonus_rate = card.supportDeckBonus;
                    py_card.master_rank = card.masterRank;
                    py_card.level = card.level;
                    py_card.skill_level = card.skillLevel;
                    py_card.skill_score_up = card.skill.scoreUp;
                    py_card.skill_life_recovery = static_cast<int>(card.skill.lifeRecovery);
                    py_card.episode1_read = card.episode1Read;
                    py_card.episode2_read = card.episode2Read;
                    py_card.after_training = card.afterTraining;
                    py_card.default_image = mappedEnumToString(EnumMap::defaultImage, card.defaultImage);
                    py_card.has_canvas_bonus = card.hasCanvasBonus;
                    py_support.cards.push_back(std::move(py_card));
                }
                py_deck.wl_sub_deck = std::move(py_support);
            }

            ret.decks.push_back(py_deck);
        }
        return ret;
    }

public:

    // 从指定目录更新区服masterdata数据
    void update_masterdata(const std::string& base_dir, const std::string& region) {
        if (!REGION_ENUM_MAP.count(region)) 
            throw std::invalid_argument("Invalid region: " + region);
        region_masterdata[REGION_ENUM_MAP.at(region)] = std::make_shared<MasterData>();
        region_masterdata[REGION_ENUM_MAP.at(region)]->loadFromFiles(base_dir);
    }

    void update_masterdata_from_views(
        MasterDataStrings& data,
        const std::string& region,
        const std::optional<std::string>& shared_region = std::nullopt
    ) {
        if (!REGION_ENUM_MAP.count(region))
            throw std::invalid_argument("Invalid region: " + region);
        std::shared_ptr<MasterData> masterdata;
        if (shared_region.has_value()) {
            if (!REGION_ENUM_MAP.count(shared_region.value()))
                throw std::invalid_argument("Invalid shared region: " + shared_region.value());
            auto shared_region_enum = REGION_ENUM_MAP.at(shared_region.value());
            if (!region_masterdata.count(shared_region_enum))
                throw std::invalid_argument("Master data not found for shared region: " + shared_region.value());
            masterdata = std::make_shared<MasterData>(region_masterdata.at(shared_region_enum)->sharedCore());
            masterdata->loadRegionalDataFromStrings(data);
        }
        else {
            masterdata = std::make_shared<MasterData>();
            masterdata->loadFromStrings(data);
        }
        region_masterdata[REGION_ENUM_MAP.at(region)] = std::move(masterdata);
    }

    void update_masterdata_from_string_map(
        std::map<std::string, std::string> data,
        const std::string& region,
        const std::optional<std::string>& shared_region = std::nullopt
    ) {
        MasterDataStrings views;
        for (const auto& [key, value] : data)
            views.emplace(key, std::string_view(value));
        update_masterdata_from_views(views, region, shared_region);
    }

#ifdef SEKAI_DECK_RECOMMEND_PYTHON
    // 从指定string的dict更新区服masterdata数据
    void update_masterdata_from_strings(
        const py::dict& dict,
        const std::string& region,
        const std::optional<std::string>& shared_region = std::nullopt
    ) {
        // 主数据 JSON 合计数十 MiB，直接引用调用方缓冲区，避免解析期多出一份完整副本。
        // pybind11 保证实参在调用期间存活，视图不会悬垂。
        MasterDataStrings data;
        std::vector<std::string> owned;
        // 预留够用容量，保证下面的 string_view 不会因 owned 扩容而失效
        owned.reserve(dict.size());
        for (const auto& item : dict) {
            std::string key = item.first.cast<std::string>();
            if (py::isinstance<py::bytes>(item.second)) {
                char* buffer = nullptr;
                Py_ssize_t length = 0;
                if (PyBytes_AsStringAndSize(item.second.ptr(), &buffer, &length) != 0)
                    throw py::error_already_set();
                data[std::move(key)] = std::string_view(buffer, size_t(length));
            }
            else if (py::isinstance<py::str>(item.second)) {
                Py_ssize_t length = 0;
                const char* buffer = PyUnicode_AsUTF8AndSize(item.second.ptr(), &length);
                if (buffer == nullptr)
                    throw py::error_already_set();
                data[std::move(key)] = std::string_view(buffer, size_t(length));
            }
            else {
                owned.push_back(item.second.cast<std::string>());
                data[std::move(key)] = std::string_view(owned.back());
            }
        }
        update_masterdata_from_views(data, region, shared_region);
    }
#endif

    // 从指定文件更新区服musicmetas数据
    void update_musicmetas(const std::string& file_path, const std::string& region) {
        if (!REGION_ENUM_MAP.count(region)) 
            throw std::invalid_argument("Invalid region: " + region);
        region_musicmetas[REGION_ENUM_MAP.at(region)] = std::make_shared<MusicMetas>();
        region_musicmetas[REGION_ENUM_MAP.at(region)]->loadFromFile(file_path);
    }

    // 从指定string更新区服musicmetas数据
    void update_musicmetas_from_string(
        const std::string& s,
        const std::string& region,
        const std::optional<std::string>& shared_region = std::nullopt
    ) {
        if (!REGION_ENUM_MAP.count(region)) 
            throw std::invalid_argument("Invalid region: " + region);
        std::shared_ptr<MusicMetas> musicmetas;
        if (shared_region.has_value()) {
            if (!REGION_ENUM_MAP.count(shared_region.value()))
                throw std::invalid_argument("Invalid shared region: " + shared_region.value());
            auto shared_region_enum = REGION_ENUM_MAP.at(shared_region.value());
            if (!region_musicmetas.count(shared_region_enum))
                throw std::invalid_argument("Music metas not found for shared region: " + shared_region.value());
            musicmetas = std::make_shared<MusicMetas>(region_musicmetas.at(shared_region_enum)->sharedCore());
        }
        else {
            musicmetas = std::make_shared<MusicMetas>();
            musicmetas->loadFromString(s);
        }
        region_musicmetas[REGION_ENUM_MAP.at(region)] = std::move(musicmetas);
    }

    // 从 rules.pb 更新区服计分规则；空数据表示没有
    void update_music_rules_from_bytes(
        std::string_view data,
        const std::string& region,
        const std::optional<std::string>& shared_region = std::nullopt
    ) {
        if (!REGION_ENUM_MAP.count(region))
            throw std::invalid_argument("Invalid region: " + region);
        const auto target = REGION_ENUM_MAP.at(region);
        if (shared_region.has_value()) {
            if (!REGION_ENUM_MAP.count(shared_region.value()))
                throw std::invalid_argument("Invalid shared region: " + shared_region.value());
            const auto shared = region_music_rules.find(REGION_ENUM_MAP.at(shared_region.value()));
            if (shared == region_music_rules.end())
                region_music_rules.erase(target);
            else
                region_music_rules[target] = shared->second;
        }
        else if (data.empty())
            region_music_rules.erase(target);
        else
            region_music_rules[target] = std::make_shared<const MusicRules>(MusicRules::decode(data));
    }

    // 推荐卡组；chart 为请求歌曲和难度的谱面数据（charts/{歌曲}_{难度}.pb），可以为空
    PyDeckRecommendResult recommend(const PyDeckRecommendOptions& pyoptions, std::string_view chart = {}) const {
        const long long startNs = std::chrono::duration_cast<std::chrono::nanoseconds>(
            std::chrono::steady_clock::now().time_since_epoch()).count();
        auto options = construct_options_from_py(pyoptions);

        RecommendResult result;

        if (options.config.target == RecommendTarget::Mysekai) {
            MysekaiDeckRecommend mysekaiDeckRecommend(options.dataProvider);
            result = mysekaiDeckRecommend.recommendMysekaiDeck(
                options.eventId,
                options.config,
                options.worldBloomCharacterId
            );
        } else if (Enums::LiveType::isChallenge(options.liveType)) {
            ChallengeLiveDeckRecommend challengeLiveDeckRecommend(options.dataProvider);
            result = challengeLiveDeckRecommend.recommendChallengeLiveDeck(
                options.liveType,
                options.challengeLiveCharacterId,
                options.config
            );
        } else {
            EventDeckRecommend eventDeckRecommend(options.dataProvider);
            result = eventDeckRecommend.recommendEventDeck(
                options.eventId,
                options.liveType,
                options.config,
                options.worldBloomCharacterId
            );
        }

        // 组合算法时按请求顺序，单算法时只有一项
        auto requestedAlgorithms = options.config.algorithms;
        if (requestedAlgorithms.empty())
            requestedAlgorithms.push_back(options.config.algorithm);
        auto pyResult = construct_result_to_py(result, requestedAlgorithms);
        if (options.config.target != RecommendTarget::Mysekai && !result.decks.empty())
            attach_score_ranges(pyResult, result, options, chart);
        pyResult.total_ms = double(std::chrono::duration_cast<std::chrono::nanoseconds>(
            std::chrono::steady_clock::now().time_since_epoch()).count() - startNs) / 1e6;
        return pyResult;
    }

private:

    static std::optional<std::string> score_max_source_name(ScoreMaxSource source) {
        if (source == ScoreMaxSource::micro)
            return "micro";
        if (source == ScoreMaxSource::skillOrder)
            return "skill_order";
        return std::nullopt;
    }

    // 只给返回的卡组算分数区间，不影响搜索。谱面数据缺失或解析失败时只按技能顺序给区间。
    void attach_score_ranges(
        PyDeckRecommendResult& pyResult,
        const RecommendResult& result,
        const DeckRecommendOptions& options,
        std::string_view chartData
    ) const {
        LiveScoreRangeCalculator::Options rangeOptions;
        rangeOptions.liveType = options.liveType;
        rangeOptions.liveSkillOrder = options.config.liveSkillOrder;
        rangeOptions.specificSkillOrder = options.config.specificSkillOrder;
        rangeOptions.multiTeammateScoreUp = options.config.multiTeammateScoreUp;
        rangeOptions.multiTeammatePower = options.config.multiTeammatePower;
        if (!Enums::LiveType::isChallenge(options.liveType)) {
            const auto& masterData = *options.dataProvider.masterData;
            const int eventType = EventService(options.dataProvider)
                .getEventConfig(options.eventId, options.worldBloomCharacterId).eventType;
            // 同 EventDeckRecommend：5v5 活动的协力按对战 Live 算
            if (eventType == Enums::EventType::cheerful && options.liveType == Enums::LiveType::multi_live)
                rangeOptions.liveType = Enums::LiveType::cheerful_live;
            const bool noEvent = options.eventId == masterData.getNoEventFakeEventId(Enums::EventType::marathon)
                || options.eventId == masterData.getNoEventFakeEventId(Enums::EventType::cheerful);
            if (!(noEvent && options.config.target == RecommendTarget::Score))
                rangeOptions.eventType = eventType;
        }
        const auto musicMeta = LiveCalculator(options.dataProvider)
            .getMusicMeta(options.config.musicId, options.config.musicDiff);
        const auto rules = region_music_rules.find(options.dataProvider.region);
        std::optional<LiveScoreRangeCalculator> calculator;
        if (!chartData.empty() && rules != region_music_rules.end()) {
            try {
                const auto chart = MusicChart::decode(chartData);
                calculator.emplace(options.dataProvider, musicMeta, rangeOptions, rules->second.get(), &chart);
            }
            catch (const std::exception&) {
            }
        }
        try {
            if (!calculator.has_value())
                calculator.emplace(options.dataProvider, musicMeta, rangeOptions, nullptr, nullptr);
        }
        catch (const std::exception&) {
            return;
        }
        for (size_t i = 0; i < result.decks.size(); ++i) {
            const auto range = calculator->calculate(result.decks[i]);
            auto& deck = pyResult.decks[i];
            deck.score_min = range.score.min;
            deck.score_max = range.score.max;
            deck.score_max_source = score_max_source_name(range.score.maxSource);
            deck.live_score_min = range.liveScore.min;
            deck.live_score_max = range.liveScore.max;
            deck.live_score_max_source = score_max_source_name(range.liveScore.maxSource);
        }
    }

};


#ifdef SEKAI_DECK_RECOMMEND_PYTHON
PYBIND11_MODULE(sekai_deck_recommend, m) {
    m.doc() = "pybind11 sekai_deck_recommend plugin";

    m.def("init_data_path", &init_data_path);

    py::class_<PyUserData>(m, "DeckRecommendUserData")
        .def(py::init<>())
        .def(py::init<const PyUserData&>())
        .def("load_from_file", &PyUserData::load_from_file)
        .def("load_from_bytes", &PyUserData::load_from_bytes);

    py::class_<PyCardConfig>(m, "DeckRecommendCardConfig")
        .def(py::init<>())
        .def(py::init<const PyCardConfig&>())
        .def("to_dict", &PyCardConfig::to_dict)
        .def_static("from_dict", &PyCardConfig::from_dict)
        .def_readwrite("disable", &PyCardConfig::disable)
        .def_readwrite("level_max", &PyCardConfig::level_max)
        .def_readwrite("episode_read", &PyCardConfig::episode_read)
        .def_readwrite("canvas", &PyCardConfig::canvas)
        .def_readwrite("master_rank", &PyCardConfig::master_rank)
        .def_readwrite("skill_level", &PyCardConfig::skill_level);

    py::class_<PySingleCardConfig>(m, "DeckRecommendSingleCardConfig")
        .def(py::init<>())
        .def(py::init<const PySingleCardConfig&>())
        .def("to_dict", &PySingleCardConfig::to_dict)
        .def_static("from_dict", &PySingleCardConfig::from_dict)
        .def_readwrite("card_id", &PySingleCardConfig::card_id)
        .def_readwrite("disable", &PySingleCardConfig::disable)
        .def_readwrite("level_max", &PySingleCardConfig::level_max)
        .def_readwrite("episode_read", &PySingleCardConfig::episode_read)
        .def_readwrite("canvas", &PySingleCardConfig::canvas)
        .def_readwrite("master_rank", &PySingleCardConfig::master_rank)
        .def_readwrite("skill_level", &PySingleCardConfig::skill_level)
        .def_readwrite("skill_form", &PySingleCardConfig::skill_form);

    py::class_<PyGaOptions>(m, "DeckRecommendGaOptions")
        .def(py::init<>())
        .def(py::init<const PyGaOptions&>())
        .def("to_dict", &PyGaOptions::to_dict)
        .def_static("from_dict", &PyGaOptions::from_dict)
        .def_readwrite("seed", &PyGaOptions::seed)
        .def_readwrite("debug", &PyGaOptions::debug)
        .def_readwrite("max_iter", &PyGaOptions::max_iter)
        .def_readwrite("max_no_improve_iter", &PyGaOptions::max_no_improve_iter)
        .def_readwrite("pop_size", &PyGaOptions::pop_size)
        .def_readwrite("parent_size", &PyGaOptions::parent_size)
        .def_readwrite("elite_size", &PyGaOptions::elite_size)
        .def_readwrite("crossover_rate", &PyGaOptions::crossover_rate)
        .def_readwrite("base_mutation_rate", &PyGaOptions::base_mutation_rate)
        .def_readwrite("no_improve_iter_to_mutation_rate", &PyGaOptions::no_improve_iter_to_mutation_rate);
    
    py::class_<PyDeckRecommendOptions>(m, "DeckRecommendOptions")
        .def(py::init<>())
        .def(py::init<const PyDeckRecommendOptions&>())
        .def("to_dict", &PyDeckRecommendOptions::to_dict)
        .def_static("from_dict", &PyDeckRecommendOptions::from_dict)
        .def_readwrite("target", &PyDeckRecommendOptions::target)
        .def_readwrite("algorithm", &PyDeckRecommendOptions::algorithm)
        .def_readwrite("algorithms", &PyDeckRecommendOptions::algorithms)
        .def_readwrite("parallel_algorithms", &PyDeckRecommendOptions::parallel_algorithms)
        .def_readwrite("region", &PyDeckRecommendOptions::region)
        .def_readwrite("user_data_file_path", &PyDeckRecommendOptions::user_data_file_path)
        .def_readwrite("user_data_str", &PyDeckRecommendOptions::user_data_str)
        .def_readwrite("user_data", &PyDeckRecommendOptions::user_data)
        .def_readwrite("live_type", &PyDeckRecommendOptions::live_type)
        .def_readwrite("music_id", &PyDeckRecommendOptions::music_id)
        .def_readwrite("music_diff", &PyDeckRecommendOptions::music_diff)
        .def_readwrite("event_id", &PyDeckRecommendOptions::event_id)
        .def_readwrite("event_me_unit", &PyDeckRecommendOptions::event_me_unit)
        .def_readwrite("event_attr", &PyDeckRecommendOptions::event_attr)
        .def_readwrite("event_unit", &PyDeckRecommendOptions::event_unit)
        .def_readwrite("event_type", &PyDeckRecommendOptions::event_type)
        .def_readwrite("world_bloom_event_turn", &PyDeckRecommendOptions::world_bloom_event_turn)
        .def_readwrite("world_bloom_event_group", &PyDeckRecommendOptions::world_bloom_event_group)
        .def_readwrite("world_bloom_character_id", &PyDeckRecommendOptions::world_bloom_character_id)
        .def_readwrite("challenge_live_character_id", &PyDeckRecommendOptions::challenge_live_character_id)
        .def_readwrite("limit", &PyDeckRecommendOptions::limit)
        .def_readwrite("member", &PyDeckRecommendOptions::member)
        .def_readwrite("timeout_ms", &PyDeckRecommendOptions::timeout_ms)
        .def_readwrite("rarity_1_config", &PyDeckRecommendOptions::rarity_1_config)
        .def_readwrite("rarity_2_config", &PyDeckRecommendOptions::rarity_2_config)
        .def_readwrite("rarity_3_config", &PyDeckRecommendOptions::rarity_3_config)
        .def_readwrite("rarity_birthday_config", &PyDeckRecommendOptions::rarity_birthday_config)
        .def_readwrite("rarity_4_config", &PyDeckRecommendOptions::rarity_4_config)
        .def_readwrite("single_card_configs", &PyDeckRecommendOptions::single_card_configs)
        .def_readwrite("filter_other_unit", &PyDeckRecommendOptions::filter_other_unit)
        .def_readwrite("fixed_cards", &PyDeckRecommendOptions::fixed_cards)
        .def_readwrite("fixed_characters", &PyDeckRecommendOptions::fixed_characters)
        .def_readwrite("own_all_bonus_cards", &PyDeckRecommendOptions::own_all_bonus_cards)
        .def_readwrite("bonus_card_attr", &PyDeckRecommendOptions::bonus_card_attr)
        .def_readwrite("bonus_card_unit", &PyDeckRecommendOptions::bonus_card_unit)
        .def_readwrite("bonus_card_config", &PyDeckRecommendOptions::bonus_card_config)
        .def_readwrite("target_bonus_list", &PyDeckRecommendOptions::target_bonus_list)
        .def_readwrite("skill_reference_choose_strategy", &PyDeckRecommendOptions::skill_reference_choose_strategy)
        .def_readwrite("keep_after_training_state", &PyDeckRecommendOptions::keep_after_training_state)
        .def_readwrite("multi_unit_bonus_evaluation", &PyDeckRecommendOptions::multi_unit_bonus_evaluation)
        .def_readwrite("multi_live_teammate_score_up", &PyDeckRecommendOptions::multi_live_teammate_score_up)
        .def_readwrite("multi_live_teammate_power", &PyDeckRecommendOptions::multi_live_teammate_power)
        .def_readwrite("best_skill_as_leader", &PyDeckRecommendOptions::best_skill_as_leader)
        .def_readwrite("multi_live_score_up_lower_bound", &PyDeckRecommendOptions::multi_live_score_up_lower_bound)
        .def_readwrite("skill_order_choose_strategy", &PyDeckRecommendOptions::skill_order_choose_strategy)
         .def_readwrite("specific_skill_order", &PyDeckRecommendOptions::specific_skill_order)
         .def_readwrite("ga_options", &PyDeckRecommendOptions::ga_options)
         .def_readwrite("area_item_config", &PyDeckRecommendOptions::area_item_config)
         .def_readwrite("character_rank_config", &PyDeckRecommendOptions::character_rank_config)
         .def_readwrite("honor_config", &PyDeckRecommendOptions::honor_config)
         .def_readwrite("mysekai_config", &PyDeckRecommendOptions::mysekai_config);

    py::class_<PyRecommendCard>(m, "RecommendCard")
        .def(py::init<>())
        .def(py::init<const PyRecommendCard&>())
        .def("to_dict", &PyRecommendCard::to_dict)
         .def_static("from_dict", &PyRecommendCard::from_dict)
         .def_readwrite("card_id", &PyRecommendCard::card_id)
         .def_readwrite("character_id", &PyRecommendCard::character_id)
         .def_readwrite("card_rarity_type", &PyRecommendCard::card_rarity_type)
         .def_readwrite("attr", &PyRecommendCard::attr)
         .def_readwrite("total_power", &PyRecommendCard::total_power)
         .def_readwrite("base_power", &PyRecommendCard::base_power)
         .def_readwrite("area_item_bonus_power", &PyRecommendCard::area_item_bonus_power)
         .def_readwrite("character_bonus_power", &PyRecommendCard::character_bonus_power)
         .def_readwrite("fixture_bonus_power", &PyRecommendCard::fixture_bonus_power)
         .def_readwrite("gate_bonus_power", &PyRecommendCard::gate_bonus_power)
         .def_readwrite("event_bonus_rate", &PyRecommendCard::event_bonus_rate)
         .def_readwrite("support_deck_bonus_rate", &PyRecommendCard::support_deck_bonus_rate)
        .def_readwrite("master_rank", &PyRecommendCard::master_rank)
        .def_readwrite("level", &PyRecommendCard::level)
        .def_readwrite("skill_level", &PyRecommendCard::skill_level)
        .def_readwrite("skill_score_up", &PyRecommendCard::skill_score_up)
        .def_readwrite("skill_life_recovery", &PyRecommendCard::skill_life_recovery)
        .def_readwrite("episode1_read", &PyRecommendCard::episode1_read)
        .def_readwrite("episode2_read", &PyRecommendCard::episode2_read)
        .def_readwrite("after_training", &PyRecommendCard::after_training)
         .def_readwrite("default_image", &PyRecommendCard::default_image)
         .def_readwrite("has_canvas_bonus", &PyRecommendCard::has_canvas_bonus);

    py::class_<PyRecommendSupportDeck>(m, "RecommendSupportDeck")
        .def(py::init<>())
        .def(py::init<const PyRecommendSupportDeck&>())
        .def("to_dict", &PyRecommendSupportDeck::to_dict)
        .def_static("from_dict", &PyRecommendSupportDeck::from_dict)
        .def_readwrite("character_id", &PyRecommendSupportDeck::character_id)
        .def_readwrite("capacity", &PyRecommendSupportDeck::capacity)
        .def_readwrite("bonus_rate", &PyRecommendSupportDeck::bonus_rate)
        .def_readwrite("cards", &PyRecommendSupportDeck::cards);

    py::class_<PyRecommendDeck>(m, "RecommendDeck")
        .def(py::init<>())
        .def(py::init<const PyRecommendDeck&>())
        .def("to_dict", &PyRecommendDeck::to_dict)
        .def_static("from_dict", &PyRecommendDeck::from_dict)
        .def_readwrite("score", &PyRecommendDeck::score)
        .def_readwrite("live_score", &PyRecommendDeck::live_score)
        .def_readwrite("mysekai_event_point", &PyRecommendDeck::mysekai_event_point)
        .def_readwrite("total_power", &PyRecommendDeck::total_power)
        .def_readwrite("base_power", &PyRecommendDeck::base_power)
        .def_readwrite("area_item_bonus_power", &PyRecommendDeck::area_item_bonus_power)
        .def_readwrite("character_bonus_power", &PyRecommendDeck::character_bonus_power)
        .def_readwrite("honor_bonus_power", &PyRecommendDeck::honor_bonus_power)
        .def_readwrite("fixture_bonus_power", &PyRecommendDeck::fixture_bonus_power)
        .def_readwrite("gate_bonus_power", &PyRecommendDeck::gate_bonus_power)
        .def_readwrite("event_bonus_rate", &PyRecommendDeck::event_bonus_rate)
        .def_readwrite("support_deck_bonus_rate", &PyRecommendDeck::support_deck_bonus_rate)
         .def_readwrite("multi_live_score_up", &PyRecommendDeck::multi_live_score_up)
         .def_readwrite("event_diff_attr_bonus_rate", &PyRecommendDeck::event_diff_attr_bonus_rate)
         .def_readwrite("event_shuffle_unit_bonus_rate", &PyRecommendDeck::event_shuffle_unit_bonus_rate)
         .def_readwrite("wl_sub_deck", &PyRecommendDeck::wl_sub_deck)
         .def_readwrite("algorithms", &PyRecommendDeck::algorithms)
        .def_readwrite("score_min", &PyRecommendDeck::score_min)
        .def_readwrite("score_max", &PyRecommendDeck::score_max)
        .def_readwrite("score_max_source", &PyRecommendDeck::score_max_source)
        .def_readwrite("live_score_min", &PyRecommendDeck::live_score_min)
        .def_readwrite("live_score_max", &PyRecommendDeck::live_score_max)
        .def_readwrite("live_score_max_source", &PyRecommendDeck::live_score_max_source)
        .def_readwrite("cards", &PyRecommendDeck::cards);
    
    py::class_<PyDeckRecommendResult>(m, "DeckRecommendResult")
        .def(py::init<>())
        .def(py::init<const PyDeckRecommendResult&>())
        .def("to_dict", &PyDeckRecommendResult::to_dict)
        .def_static("from_dict", &PyDeckRecommendResult::from_dict)
        .def_readwrite("decks", &PyDeckRecommendResult::decks)
        .def_readwrite("total_ms", &PyDeckRecommendResult::total_ms)
        .def_readwrite("algorithm_ms", &PyDeckRecommendResult::algorithm_ms);

    py::class_<SekaiDeckRecommend>(m, "SekaiDeckRecommend")
        .def(py::init<>())
        .def(py::init<const SekaiDeckRecommend&>())
        .def("update_masterdata", &SekaiDeckRecommend::update_masterdata)
        .def(
            "update_masterdata_from_strings",
            &SekaiDeckRecommend::update_masterdata_from_strings,
            py::arg("data"),
            py::arg("region"),
            py::arg("shared_region") = std::nullopt
        )
        .def("update_musicmetas", &SekaiDeckRecommend::update_musicmetas)
        .def(
            "update_musicmetas_from_string",
            &SekaiDeckRecommend::update_musicmetas_from_string,
            py::arg("data"),
            py::arg("region"),
            py::arg("shared_region") = std::nullopt
        )
        .def(
            "update_music_rules",
            [](SekaiDeckRecommend& self, const py::bytes& data, const std::string& region,
               const std::optional<std::string>& shared_region) {
                self.update_music_rules_from_bytes(std::string_view(data), region, shared_region);
            },
            py::arg("data"),
            py::arg("region"),
            py::arg("shared_region") = std::nullopt
        )
        .def(
            "recommend",
            [](const SekaiDeckRecommend& self, const PyDeckRecommendOptions& options, const std::optional<py::bytes>& chart) {
                return chart.has_value() ? self.recommend(options, std::string_view(*chart)) : self.recommend(options);
            },
            py::arg("options"),
            py::arg("chart") = std::nullopt
        );
}
#else
namespace {

template<typename T>
void readOptional(const json& data, const char* key, std::optional<T>& target) {
    const auto it = data.find(key);
    if (it != data.end() && !it->is_null())
        target = it->get<T>();
}

PyCardConfig cardConfigFromJson(const json& data) {
    PyCardConfig config;
    readOptional(data, "disable", config.disable);
    readOptional(data, "level_max", config.level_max);
    readOptional(data, "episode_read", config.episode_read);
    readOptional(data, "canvas", config.canvas);
    readOptional(data, "master_rank", config.master_rank);
    readOptional(data, "skill_level", config.skill_level);
    return config;
}

PySingleCardConfig singleCardConfigFromJson(const json& data) {
    PySingleCardConfig config;
    config.card_id = data.at("card_id").get<int>();
    readOptional(data, "disable", config.disable);
    readOptional(data, "level_max", config.level_max);
    readOptional(data, "episode_read", config.episode_read);
    readOptional(data, "canvas", config.canvas);
    readOptional(data, "master_rank", config.master_rank);
    readOptional(data, "skill_level", config.skill_level);
    readOptional(data, "skill_form", config.skill_form);
    return config;
}

PyGaOptions gaOptionsFromJson(const json& data) {
    PyGaOptions options;
    readOptional(data, "seed", options.seed);
    readOptional(data, "debug", options.debug);
    readOptional(data, "max_iter", options.max_iter);
    readOptional(data, "max_no_improve_iter", options.max_no_improve_iter);
    readOptional(data, "pop_size", options.pop_size);
    readOptional(data, "parent_size", options.parent_size);
    readOptional(data, "elite_size", options.elite_size);
    readOptional(data, "crossover_rate", options.crossover_rate);
    readOptional(data, "base_mutation_rate", options.base_mutation_rate);
    readOptional(data, "no_improve_iter_to_mutation_rate", options.no_improve_iter_to_mutation_rate);
    return options;
}

PyDeckRecommendOptions optionsFromJson(const json& data, const std::string& userData) {
    PyDeckRecommendOptions options;
    readOptional(data, "target", options.target);
    readOptional(data, "algorithm", options.algorithm);
    readOptional(data, "algorithms", options.algorithms);
    readOptional(data, "parallel_algorithms", options.parallel_algorithms);
    readOptional(data, "region", options.region);
    options.user_data_str = userData;
    readOptional(data, "live_type", options.live_type);
    readOptional(data, "music_id", options.music_id);
    readOptional(data, "music_diff", options.music_diff);
    readOptional(data, "event_id", options.event_id);
    readOptional(data, "event_me_unit", options.event_me_unit);
    readOptional(data, "event_attr", options.event_attr);
    readOptional(data, "event_unit", options.event_unit);
    readOptional(data, "event_type", options.event_type);
    readOptional(data, "world_bloom_event_turn", options.world_bloom_event_turn);
    readOptional(data, "world_bloom_event_group", options.world_bloom_event_group);
    readOptional(data, "world_bloom_character_id", options.world_bloom_character_id);
    readOptional(data, "challenge_live_character_id", options.challenge_live_character_id);
    readOptional(data, "limit", options.limit);
    readOptional(data, "member", options.member);
    readOptional(data, "timeout_ms", options.timeout_ms);

    const auto readCardConfig = [&](const char* key, std::optional<PyCardConfig>& target) {
        const auto it = data.find(key);
        if (it != data.end() && !it->is_null())
            target = cardConfigFromJson(*it);
    };
    readCardConfig("rarity_1_config", options.rarity_1_config);
    readCardConfig("rarity_2_config", options.rarity_2_config);
    readCardConfig("rarity_3_config", options.rarity_3_config);
    readCardConfig("rarity_birthday_config", options.rarity_birthday_config);
    readCardConfig("rarity_4_config", options.rarity_4_config);

    const auto singleCardConfigs = data.find("single_card_configs");
    if (singleCardConfigs != data.end() && !singleCardConfigs->is_null()) {
        options.single_card_configs = std::vector<PySingleCardConfig>{};
        for (const auto& item : *singleCardConfigs)
            options.single_card_configs->push_back(singleCardConfigFromJson(item));
    }

    readOptional(data, "filter_other_unit", options.filter_other_unit);
    readOptional(data, "fixed_cards", options.fixed_cards);
    readOptional(data, "fixed_characters", options.fixed_characters);
    readOptional(data, "own_all_bonus_cards", options.own_all_bonus_cards);
    readOptional(data, "bonus_card_attr", options.bonus_card_attr);
    readOptional(data, "bonus_card_unit", options.bonus_card_unit);
    readCardConfig("bonus_card_config", options.bonus_card_config);
    readOptional(data, "target_bonus_list", options.target_bonus_list);
    readOptional(data, "skill_reference_choose_strategy", options.skill_reference_choose_strategy);
    readOptional(data, "keep_after_training_state", options.keep_after_training_state);
    readOptional(data, "multi_unit_bonus_evaluation", options.multi_unit_bonus_evaluation);
    readOptional(data, "multi_live_teammate_score_up", options.multi_live_teammate_score_up);
    readOptional(data, "multi_live_teammate_power", options.multi_live_teammate_power);
    readOptional(data, "best_skill_as_leader", options.best_skill_as_leader);
    readOptional(data, "multi_live_score_up_lower_bound", options.multi_live_score_up_lower_bound);
    readOptional(data, "skill_order_choose_strategy", options.skill_order_choose_strategy);
    readOptional(data, "specific_skill_order", options.specific_skill_order);

    if (const auto it = data.find("area_item_config"); it != data.end() && !it->is_null())
        options.area_item_config = *it;
    if (const auto it = data.find("character_rank_config"); it != data.end() && !it->is_null())
        options.character_rank_config = *it;
    if (const auto it = data.find("honor_config"); it != data.end() && !it->is_null())
        options.honor_config = *it;
    if (const auto it = data.find("mysekai_config"); it != data.end() && !it->is_null())
        options.mysekai_config = *it;

    const auto gaOptions = data.find("ga_options");
    if (gaOptions != data.end() && !gaOptions->is_null())
        options.ga_options = gaOptionsFromJson(*gaOptions);
    return options;
}

PyDeckRecommendOptions optionsFromJson(const json& data) {
    auto options = optionsFromJson(data, std::string{});
    options.user_data_str.reset();
    auto userData = std::make_shared<UserData>();
    userData->loadFromJson(data.at("user_data"));
    options.user_data = PyUserData{std::move(userData)};
    return options;
}

json resultToJson(const PyDeckRecommendResult& result) {
    json decks = json::array();
    for (const auto& deck : result.decks) {
        json cards = json::array();
        for (const auto& card : deck.cards) {
            cards.push_back({
                {"card_id", card.card_id},
                {"character_id", card.character_id},
                {"card_rarity_type", card.card_rarity_type},
                {"attr", card.attr},
                {"total_power", card.total_power},
                {"base_power", card.base_power},
                {"area_item_bonus_power", card.area_item_bonus_power},
                {"character_bonus_power", card.character_bonus_power},
                {"fixture_bonus_power", card.fixture_bonus_power},
                {"gate_bonus_power", card.gate_bonus_power},
                {"event_bonus_rate", card.event_bonus_rate},
                {"support_deck_bonus_rate", card.support_deck_bonus_rate},
                {"master_rank", card.master_rank},
                {"level", card.level},
                {"skill_level", card.skill_level},
                {"skill_score_up", card.skill_score_up},
                {"skill_life_recovery", card.skill_life_recovery},
                {"episode1_read", card.episode1_read},
                {"episode2_read", card.episode2_read},
                {"after_training", card.after_training},
                {"default_image", card.default_image},
                {"has_canvas_bonus", card.has_canvas_bonus},
            });
        }
        json wlSubDeck = nullptr;
        if (deck.wl_sub_deck.has_value()) {
            json subCards = json::array();
            for (const auto& card : deck.wl_sub_deck->cards) {
                subCards.push_back({
                    {"card_id", card.card_id},
                    {"character_id", card.character_id},
                    {"card_rarity_type", card.card_rarity_type},
                    {"attr", card.attr},
                    {"total_power", card.total_power},
                    {"base_power", card.base_power},
                    {"area_item_bonus_power", card.area_item_bonus_power},
                    {"character_bonus_power", card.character_bonus_power},
                    {"fixture_bonus_power", card.fixture_bonus_power},
                    {"gate_bonus_power", card.gate_bonus_power},
                    {"event_bonus_rate", card.event_bonus_rate},
                    {"support_deck_bonus_rate", card.support_deck_bonus_rate},
                    {"master_rank", card.master_rank},
                    {"level", card.level},
                    {"skill_level", card.skill_level},
                    {"skill_score_up", card.skill_score_up},
                    {"skill_life_recovery", card.skill_life_recovery},
                    {"episode1_read", card.episode1_read},
                    {"episode2_read", card.episode2_read},
                    {"after_training", card.after_training},
                    {"default_image", card.default_image},
                    {"has_canvas_bonus", card.has_canvas_bonus},
                });
            }
            wlSubDeck = {
                {"character_id", deck.wl_sub_deck->character_id},
                {"capacity", deck.wl_sub_deck->capacity},
                {"bonus_rate", deck.wl_sub_deck->bonus_rate},
                {"cards", std::move(subCards)},
            };
        }
        json deckJson = {
            {"score", deck.score},
            {"live_score", deck.live_score},
            {"mysekai_event_point", deck.mysekai_event_point},
            {"total_power", deck.total_power},
            {"base_power", deck.base_power},
            {"area_item_bonus_power", deck.area_item_bonus_power},
            {"character_bonus_power", deck.character_bonus_power},
            {"honor_bonus_power", deck.honor_bonus_power},
            {"fixture_bonus_power", deck.fixture_bonus_power},
            {"gate_bonus_power", deck.gate_bonus_power},
            {"event_bonus_rate", deck.event_bonus_rate},
            {"support_deck_bonus_rate", deck.support_deck_bonus_rate},
            {"multi_live_score_up", deck.multi_live_score_up},
            {"event_diff_attr_bonus_rate", deck.event_diff_attr_bonus_rate},
            {"event_shuffle_unit_bonus_rate", deck.event_shuffle_unit_bonus_rate},
            {"algorithms", deck.algorithms},
            {"cards", std::move(cards)},
        };
        if (deck.score_min.has_value()) {
            const auto source = [](const std::optional<std::string>& value) {
                return value.has_value() ? json(*value) : json(nullptr);
            };
            deckJson["score_min"] = *deck.score_min;
            deckJson["score_max"] = *deck.score_max;
            deckJson["score_max_source"] = source(deck.score_max_source);
            deckJson["live_score_min"] = *deck.live_score_min;
            deckJson["live_score_max"] = *deck.live_score_max;
            deckJson["live_score_max_source"] = source(deck.live_score_max_source);
        }
        if (deck.wl_sub_deck.has_value())
            deckJson["wl_sub_deck"] = std::move(wlSubDeck);
        decks.push_back(std::move(deckJson));
    }
    return {
        {"decks", std::move(decks)},
        {"total_ms", result.total_ms},
        {"algorithm_ms", result.algorithm_ms},
    };
}

#ifdef __EMSCRIPTEN__
class WasmDeckRecommendEngine {
    SekaiDeckRecommend engine;
    std::map<std::string, std::string> pendingMasterdata;

public:
    WasmDeckRecommendEngine() {
        init_data_path("/data");
    }

    std::string masterdataManifest() const {
        return json({
            {"required", requiredMasterDataKeys},
            {"optional", notRequiredMasterDataKeys},
        }).dump();
    }

    void beginMasterdataUpdate() {
        pendingMasterdata.clear();
    }

    void addMasterdata(const std::string& key, const std::string& data) {
        pendingMasterdata[key] = data;
    }

    std::string commitMasterdataUpdate(const std::string& region) {
        try {
            engine.update_masterdata_from_string_map(std::move(pendingMasterdata), region);
            pendingMasterdata.clear();
            return {};
        }
        catch (const std::exception& error) {
            pendingMasterdata.clear();
            return error.what();
        }
    }

    std::string updateMusicmetas(const std::string& data, const std::string& region) {
        try {
            engine.update_musicmetas_from_string(data, region);
            return {};
        }
        catch (const std::exception& error) {
            return error.what();
        }
    }

    // 谱面计分规则 rules.pb（Uint8Array）
    std::string updateMusicRules(const std::string& region, const emscripten::val& data) {
        try {
            const auto bytes = emscripten::convertJSArrayToNumberVector<uint8_t>(data);
            engine.update_music_rules_from_bytes(
                std::string_view(reinterpret_cast<const char*>(bytes.data()), bytes.size()), region);
            return {};
        }
        catch (const std::exception& error) {
            return error.what();
        }
    }
    std::string recommend(const std::string& optionsData, const std::string& userData) {
        try {
            const auto options = optionsFromJson(json::parse(optionsData), userData);
            return resultToJson(engine.recommend(options)).dump();
        }
        catch (const std::exception& error) {
            return json({{"error", error.what()}}).dump();
        }
    }
    // chart 为请求歌曲和难度的谱面数据（Uint8Array），结果卡组带上微操上限
    std::string recommendWithChart(const std::string& optionsData, const std::string& userData, const emscripten::val& chart) {
        try {
            const auto options = optionsFromJson(json::parse(optionsData), userData);
            const auto bytes = emscripten::convertJSArrayToNumberVector<uint8_t>(chart);
            return resultToJson(engine.recommend(
                options, std::string_view(reinterpret_cast<const char*>(bytes.data()), bytes.size()))).dump();
        }
        catch (const std::exception& error) {
            return json({{"error", error.what()}}).dump();
        }
    }
};

}

EMSCRIPTEN_BINDINGS(sekai_deck_recommend_wasm) {
    emscripten::class_<WasmDeckRecommendEngine>("SekaiDeckRecommend")
        .constructor<>()
        .function("masterdataManifest", &WasmDeckRecommendEngine::masterdataManifest)
        .function("beginMasterdataUpdate", &WasmDeckRecommendEngine::beginMasterdataUpdate)
        .function("addMasterdata", &WasmDeckRecommendEngine::addMasterdata)
        .function("commitMasterdataUpdate", &WasmDeckRecommendEngine::commitMasterdataUpdate)
        .function("updateMusicmetas", &WasmDeckRecommendEngine::updateMusicmetas)
        .function("updateMusicRules", &WasmDeckRecommendEngine::updateMusicRules)
        .function("recommend", &WasmDeckRecommendEngine::recommend)
        .function("recommendWithChart", &WasmDeckRecommendEngine::recommendWithChart);
}
#else
}

namespace sekai_deck_recommend {

class NativeEngine::Impl {
public:
    SekaiDeckRecommend engine;
};

NativeEngine::NativeEngine() : impl(std::make_unique<Impl>()) {}

NativeEngine::NativeEngine(const NativeEngine& other) : impl(std::make_unique<Impl>(*other.impl)) {}

NativeEngine::NativeEngine(NativeEngine&& other) noexcept = default;

NativeEngine& NativeEngine::operator=(const NativeEngine& other) {
    if (this != &other)
        impl = std::make_unique<Impl>(*other.impl);
    return *this;
}

NativeEngine& NativeEngine::operator=(NativeEngine&& other) noexcept = default;

NativeEngine::~NativeEngine() = default;

void NativeEngine::updateMasterdata(
    std::map<std::string, std::string> data,
    const std::string& region,
    const std::optional<std::string>& sharedRegion
) {
    impl->engine.update_masterdata_from_string_map(std::move(data), region, sharedRegion);
}

void NativeEngine::updateMusicmetas(
    const std::string& data,
    const std::string& region,
    const std::optional<std::string>& sharedRegion
) {
    impl->engine.update_musicmetas_from_string(data, region, sharedRegion);
}

void NativeEngine::updateMusicRules(
    std::string_view data,
    const std::string& region,
    const std::optional<std::string>& sharedRegion
) {
    impl->engine.update_music_rules_from_bytes(data, region, sharedRegion);
}

nlohmann::json NativeEngine::recommend(const nlohmann::json& options, std::string_view chart) const {
    return resultToJson(impl->engine.recommend(optionsFromJson(options), chart));
}

void initializeDataPath(const std::string& path) {
    init_data_path(path);
}

const std::vector<std::string>& requiredMasterdataKeys() {
    return requiredMasterDataKeys;
}

const std::vector<std::string>& optionalMasterdataKeys() {
    return notRequiredMasterDataKeys;
}

const std::vector<std::string>& regionalMasterdataKeys() {
    return regionalMasterDataKeys;
}

}
#endif
#endif
