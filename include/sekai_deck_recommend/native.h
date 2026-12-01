#pragma once

#include <map>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include <nlohmann/json.hpp>

namespace sekai_deck_recommend {

class NativeEngine {
public:
    NativeEngine();
    NativeEngine(const NativeEngine& other);
    NativeEngine(NativeEngine&& other) noexcept;
    NativeEngine& operator=(const NativeEngine& other);
    NativeEngine& operator=(NativeEngine&& other) noexcept;
    ~NativeEngine();

    void updateMasterdata(
        std::map<std::string, std::string> data,
        const std::string& region,
        const std::optional<std::string>& sharedRegion = std::nullopt
    );

    void updateMusicmetas(
        const std::string& data,
        const std::string& region,
        const std::optional<std::string>& sharedRegion = std::nullopt
    );

    // 谱面计分规则 rules.pb；空数据表示没有
    void updateMusicRules(
        std::string_view data,
        const std::string& region,
        const std::optional<std::string>& sharedRegion = std::nullopt
    );

    // chart 为请求歌曲和难度的谱面数据，有它时结果卡组的分数上限按微操算
    nlohmann::json recommend(const nlohmann::json& options, std::string_view chart = {}) const;

private:
    class Impl;
    std::unique_ptr<Impl> impl;
};

void initializeDataPath(const std::string& path);
const std::vector<std::string>& requiredMasterdataKeys();
const std::vector<std::string>& optionalMasterdataKeys();
// Tables loaded separately for each region even when the common master is shared.
const std::vector<std::string>& regionalMasterdataKeys();

}
