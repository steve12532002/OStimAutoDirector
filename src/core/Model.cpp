#include "core/Model.h"

#include <algorithm>
#include <cmath>
#include <fstream>
#include <nlohmann/json.hpp>

namespace oad
{
    using json = nlohmann::json;
    namespace fs = std::filesystem;

    namespace
    {
        void get(const json& j, const char* key, bool& v)
        {
            if (const auto it = j.find(key); it != j.end() && it->is_boolean()) v = it->get<bool>();
        }
        void get(const json& j, const char* key, float& v)
        {
            if (const auto it = j.find(key); it != j.end() && it->is_number()) v = it->get<float>();
        }
        void get(const json& j, const char* key, std::uint32_t& v)
        {
            if (const auto it = j.find(key); it != j.end() && it->is_number_unsigned()) v = it->get<std::uint32_t>();
        }
        void get(const json& j, const char* key, std::string& v)
        {
            if (const auto it = j.find(key); it != j.end() && it->is_string()) v = it->get<std::string>();
        }

        bool read(const fs::path& file, json& out)
        {
            std::ifstream in(file, std::ios::binary);
            if (!in) return false;
            out = json::parse(in, nullptr, false);
            return !out.is_discarded();
        }

        // 先寫暫存檔再取代，寫到一半當機也不會毀掉原檔
        bool write(const fs::path& file, const json& j)
        {
            std::error_code ec;
            fs::create_directories(file.parent_path(), ec);
            auto tmp = file;
            tmp += ".tmp";
            {
                std::ofstream out(tmp, std::ios::binary | std::ios::trunc);
                if (!out) return false;
                out << j.dump(2, ' ', false, json::error_handler_t::replace);
                if (!out.flush()) return false;
            }
            fs::rename(tmp, file, ec);
            return !ec;
        }

        float clampf(float v, float lo, float hi, float def) { return std::isfinite(v) ? std::clamp(v, lo, hi) : def; }
    }

    void sanitize(Settings& s)
    {
        s.startDelay = clampf(s.startDelay, 0, 60, 5);
        s.minStageSeconds = clampf(s.minStageSeconds, 1, 300, 10);
        s.plateauSeconds = clampf(s.plateauSeconds, 5, 600, 25);
        s.finalMaxSeconds = clampf(s.finalMaxSeconds, 15, 1800, 150);
        s.afterglowSeconds = clampf(s.afterglowSeconds, 0, 120, 6);
        s.returnSeconds = clampf(s.returnSeconds, 2, 120, 8);
        if (s.metric < Metric::Highest || s.metric > Metric::Lowest) s.metric = Metric::Highest;
    }

    void sanitize(AnimationSet& set)
    {
        for (auto& st : set.stages) {
            st.threshold = clampf(st.threshold, 0, 99, 0);
            st.sceneSeconds = clampf(st.sceneSeconds, 5, 600, 30);
            st.maxSeconds = clampf(st.maxSeconds, 5, 1800, 90);
            st.speedFrom = clampf(st.speedFrom, 0, 1, 0);
            st.speedTo = clampf(st.speedTo, 0, 1, 1);
        }
        std::stable_sort(set.stages.begin(), set.stages.end(), [](const Stage& a, const Stage& b) { return a.threshold < b.threshold; });
    }

#define OAD_SETTINGS(X)                                                                                                    \
    X(english) X(autoStart) X(respectScripted) X(startDelay) X(minStageSeconds) X(plateauSeconds) X(holdClimax)            \
    X(finalMaxSeconds) X(assistClimax) X(afterglowSeconds) X(resetExcitement) X(controlSpeed) X(returnSeconds)             \
    X(randomSets) X(autoSets) X(mixAutoSets) X(allowStrapOn) X(keyEditor) X(keyToggle) X(keyNextSet) X(keyPrevScene)       \
    X(keyNextScene)

    bool loadSettings(const fs::path& file, Settings& out)
    {
        json j;
        if (!read(file, j) || !j.is_object()) return false;
#define X(n) get(j, #n, out.n);
        OAD_SETTINGS(X)
#undef X
        std::string m;
        get(j, "metric", m);
        out.metric = m == "average" ? Metric::Average : m == "lowest" ? Metric::Lowest : Metric::Highest;
        sanitize(out);
        return true;
    }

    bool saveSettings(const fs::path& file, const Settings& in)
    {
        json j;
#define X(n) j[#n] = in.n;
        OAD_SETTINGS(X)
#undef X
        j["metric"] = in.metric == Metric::Average ? "average" : in.metric == Metric::Lowest ? "lowest" : "highest";
        return write(file, j);
    }

    bool loadSets(const fs::path& file, std::vector<AnimationSet>& out)
    {
        json j;
        if (!read(file, j) || !j.is_object()) return false;
        const auto sets = j.find("sets");
        if (sets == j.end() || !sets->is_array()) return false;
        out.clear();
        for (const auto& js : *sets) {
            if (!js.is_object()) continue;
            AnimationSet set;
            get(js, "name", set.name);
            get(js, "enabled", set.enabled);
            if (const auto stages = js.find("stages"); stages != js.end() && stages->is_array()) {
                for (const auto& jt : *stages) {
                    if (!jt.is_object()) continue;
                    Stage st;
                    get(jt, "name", st.name);
                    get(jt, "threshold", st.threshold);
                    get(jt, "sceneSeconds", st.sceneSeconds);
                    get(jt, "maxSeconds", st.maxSeconds);
                    get(jt, "speedFrom", st.speedFrom);
                    get(jt, "speedTo", st.speedTo);
                    get(jt, "shuffle", st.shuffle);
                    if (const auto sc = jt.find("scenes"); sc != jt.end() && sc->is_array()) {
                        for (const auto& v : *sc) {
                            if (v.is_string()) st.scenes.push_back(v.get<std::string>());
                        }
                    }
                    set.stages.push_back(std::move(st));
                }
            }
            sanitize(set);
            out.push_back(std::move(set));
        }
        return true;
    }

    bool saveSets(const fs::path& file, const std::vector<AnimationSet>& in)
    {
        json sets = json::array();
        for (const auto& s : in) {
            json stages = json::array();
            for (const auto& t : s.stages) {
                stages.push_back({ { "name", t.name }, { "threshold", t.threshold }, { "sceneSeconds", t.sceneSeconds },
                    { "maxSeconds", t.maxSeconds }, { "speedFrom", t.speedFrom }, { "speedTo", t.speedTo },
                    { "shuffle", t.shuffle }, { "scenes", t.scenes } });
            }
            sets.push_back({ { "name", s.name }, { "enabled", s.enabled }, { "stages", std::move(stages) } });
        }
        return write(file, { { "version", 1 }, { "sets", std::move(sets) } });
    }
}
