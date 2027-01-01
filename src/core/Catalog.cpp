#include "core/Catalog.h"

#include <algorithm>
#include <fstream>
#include <functional>
#include <nlohmann/json.hpp>

namespace oad
{
    using json = nlohmann::json;
    namespace fs = std::filesystem;

    namespace
    {
        std::string utf8(const fs::path& p)
        {
            const auto u = p.u8string();
            return { reinterpret_cast<const char*>(u.data()), u.size() };
        }

        std::string str(const json& j, const char* key, std::string def = {})
        {
            const auto it = j.find(key);
            return it != j.end() && it->is_string() ? it->get<std::string>() : def;
        }

        float num(const json& j, const char* key, float def)
        {
            const auto it = j.find(key);
            return it != j.end() && it->is_number() ? it->get<float>() : def;
        }

        bool flag(const json& j, const char* key)
        {
            const auto it = j.find(key);
            return it != j.end() && it->is_boolean() && it->get<bool>();
        }

        template <class F>
        void lowerStrings(const json& j, const char* key, F&& f)
        {
            const auto it = j.find(key);
            if (it == j.end() || !it->is_array()) {
                return;
            }
            for (const auto& v : *it) {
                if (v.is_string()) {
                    f(toLower(v.get<std::string>()));
                }
            }
        }

        void forEachJson(const fs::path& dir, std::size_t& broken, const std::function<void(const std::string&, const json&)>& fn)
        {
            std::error_code ec;
            if (!fs::is_directory(dir, ec)) {
                return;
            }
            const auto end = fs::recursive_directory_iterator{};
            for (auto it = fs::recursive_directory_iterator(dir, fs::directory_options::skip_permission_denied, ec); !ec && it != end; it.increment(ec)) {
                if (toLower(utf8(it->path().extension())) != ".json") {
                    continue;
                }
                std::ifstream in(it->path(), std::ios::binary);
                const auto    j = json::parse(in, nullptr, false);
                if (!j.is_object()) {
                    ++broken;
                    continue;
                }
                fn(utf8(it->path().stem()), j);
            }
        }
    }

    std::string toLower(std::string s)
    {
        std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return c < 0x80 ? static_cast<char>(std::tolower(c)) : static_cast<char>(c); });
        return s;
    }

    bool fits(const Scene& scene, const std::vector<ActorInfo>& actors, const FitOptions& opt, const std::vector<std::string>& types)
    {
        if (scene.transition || scene.actors.size() != actors.size() || actors.empty()) {
            return false;
        }
        const bool anySchlong = std::any_of(actors.begin(), actors.end(), [](const ActorInfo& a) { return a.schlong; });

        for (std::size_t i = 0; i < actors.size(); ++i) {
            const auto& need = scene.actors[i];
            const auto& have = actors[i];

            if (need.type != (i < types.size() ? types[i] : std::string("npc"))) {
                return false;
            }
            if (opt.unrestricted) {
                continue;
            }
            // 女性且有 schlong 視為兩者皆可，與 OStim 的 futa 角色規則一致
            if (opt.intendedSexOnly && !need.sex.empty() && !(have.female && have.schlong) && (need.sex == "female") != have.female) {
                return false;
            }
            for (const auto& r : need.requirements) {
                if (r == "vagina" || r == "breast") {
                    if (!have.female) return false;
                } else if (r == "testicles") {
                    if (!have.schlong) return false;
                } else if (r == "penis") {
                    // OStim 允許任何 NPC 以道具擔任；預設只在全場都沒有時才這樣排
                    if (!have.schlong && anySchlong && !opt.allowStrapOn) return false;
                } else if (r == "vampire") {
                    if (!have.vampire) return false;
                } else if (r == "mouth") {
                    if (have.beast) return false;
                } else if (r == "mouthbeast" || r == "tail") {
                    if (!have.beast) return false;
                } else if (r != "anus" && r != "foot" && r != "hand" && r != "nipple") {
                    return false;  // inwater 或第三方自訂條件：無法確認就不使用
                }
            }
        }
        return true;
    }

    void Catalog::load(const fs::path& root)
    {
        _actions.clear();
        _aliases.clear();
        _scenes.clear();
        _index.clear();
        _broken = 0;
        loadActions(root / "actions");
        loadScenes(root / "scenes");
        std::sort(_scenes.begin(), _scenes.end(), [](const Scene& a, const Scene& b) { return a.key < b.key; });
        for (std::size_t i = 0; i < _scenes.size(); ++i) {
            _index[_scenes[i].key] = i;
        }
    }

    const Scene* Catalog::find(const std::string& id) const
    {
        const auto it = _index.find(toLower(id));
        return it != _index.end() ? &_scenes[it->second] : nullptr;
    }

    Scene* Catalog::find(const std::string& id) { return const_cast<Scene*>(std::as_const(*this).find(id)); }

    void Catalog::loadActions(const fs::path& dir)
    {
        forEachJson(dir, _broken, [this](const std::string& file, const json& j) {
            Action     a;
            const auto role = [&j](const char* key, Role& out) {
                const auto it = j.find(key);
                if (it == j.end() || !it->is_object()) {
                    return;
                }
                out.stimulation = num(*it, "stimulation", 0.0f);
                out.maxStimulation = num(*it, "maxStimulation", 100.0f);
                lowerStrings(*it, "requirements", [&out](std::string s) { out.requirements.insert(std::move(s)); });
            };
            role("actor", a.actor);
            role("target", a.target);
            role("performer", a.performer);
            lowerStrings(j, "tags", [&a](std::string s) { a.tags.insert(std::move(s)); });

            const auto id = toLower(file);
            lowerStrings(j, "aliases", [this, &id](std::string s) { _aliases[std::move(s)] = id; });
            _actions[id] = std::move(a);
        });
    }

    void Catalog::loadScenes(const fs::path& dir)
    {
        std::unordered_map<std::string, std::size_t> seen;
        forEachJson(dir, _broken, [&](const std::string& file, const json& j) {
            Scene s;
            s.id = file;
            s.key = toLower(file);
            s.name = str(j, "name", file);
            s.modpack = str(j, "modpack");
            s.furniture = toLower(str(j, "furniture", "none"));
            s.transition = j.contains("destination");
            s.noRandom = flag(j, "noRandomSelection");
            if (const auto it = j.find("speeds"); it != j.end() && it->is_array()) {
                s.speeds = static_cast<int>(it->size());
            }
            lowerStrings(j, "tags", [&s](std::string t) { s.tags.push_back(std::move(t)); });

            if (const auto it = j.find("actors"); it != j.end() && it->is_array()) {
                for (const auto& ja : *it) {
                    SceneActor a;
                    if (ja.is_object()) {
                        a.type = toLower(str(ja, "type", "npc"));
                        a.sex = toLower(str(ja, "intendedSex"));
                        if (a.sex != "male" && a.sex != "female") {
                            a.sex.clear();
                        }
                        lowerStrings(ja, "requirements", [&a](std::string r) { a.requirements.insert(std::move(r)); });
                    }
                    s.actors.push_back(std::move(a));
                }
            }

            std::vector<std::vector<float>> stim(s.actors.size());
            if (const auto it = j.find("actions"); it != j.end() && it->is_array()) {
                for (const auto& ja : *it) {
                    if (!ja.is_object()) {
                        continue;
                    }
                    auto type = toLower(str(ja, "type"));
                    if (const auto al = _aliases.find(type); al != _aliases.end() && !_actions.contains(type)) {
                        type = al->second;
                    }
                    s.actions.push_back(type);
                    const auto def = _actions.find(type);
                    if (def == _actions.end()) {
                        continue;
                    }
                    const auto& act = def->second;
                    const int   ai = static_cast<int>(num(ja, "actor", 0));
                    const int   ti = static_cast<int>(num(ja, "target", static_cast<float>(ai)));
                    const int   pi = static_cast<int>(num(ja, "performer", static_cast<float>(ai)));

                    // 與 OStim ChangeNode 相同：取最高刺激值，加上其餘的 10%
                    const auto apply = [&](int idx, const Role& role) {
                        if (idx < 0 || idx >= static_cast<int>(s.actors.size())) {
                            return;
                        }
                        auto& actor = s.actors[static_cast<std::size_t>(idx)];
                        actor.requirements.insert(role.requirements.begin(), role.requirements.end());
                        if (role.stimulation != 0.0f) {
                            stim[static_cast<std::size_t>(idx)].push_back(role.stimulation);
                            actor.maxStimulation = std::max(actor.maxStimulation, role.maxStimulation);
                        }
                    };
                    apply(ai, act.actor);
                    apply(ti, act.target);
                    apply(pi, act.performer);

                    auto cat = Category::Idle;
                    if (act.tags.contains("cumshot")) {
                        cat = Category::Climax;
                    } else if (act.tags.contains("intercourse")) {
                        cat = Category::Intercourse;
                    } else if (act.tags.contains("sexual")) {
                        cat = Category::Stimulation;
                    } else if (act.tags.contains("sensual") || act.tags.contains("romantic")) {
                        cat = Category::Foreplay;
                    }
                    s.category = std::max(s.category, cat);
                }
            }
            for (std::size_t i = 0; i < stim.size(); ++i) {
                auto& v = stim[i];
                std::sort(v.begin(), v.end(), std::greater<>());
                float total = 0.0f;
                for (std::size_t k = 0; k < v.size(); ++k) {
                    total += k == 0 ? v[k] : v[k] * 0.1f;
                }
                s.actors[i].stimulation = total;
                if (total <= 0.0f) {
                    s.actors[i].maxStimulation = 0.0f;
                }
            }

            if (const auto it = seen.find(s.key); it != seen.end()) {
                _scenes[it->second] = std::move(s);
            } else {
                seen[s.key] = _scenes.size();
                _scenes.push_back(std::move(s));
            }
        });
    }
}
