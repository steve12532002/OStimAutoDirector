#include "core/AutoBuilder.h"

#include <algorithm>

namespace oad
{
    std::vector<std::size_t> unsatisfied(const std::vector<const Scene*>& scenes, std::size_t actorCount)
    {
        std::vector<std::size_t> out;
        for (std::size_t i = 0; i < actorCount; ++i) {
            if (std::none_of(scenes.begin(), scenes.end(), [i](const Scene* s) { return i < s->actors.size() && s->actors[i].canClimax(); })) {
                out.push_back(i);
            }
        }
        return out;
    }

    std::optional<AnimationSet> buildSet(const std::vector<const Scene*>& usable, std::mt19937& rng, bool english)
    {
        std::vector<const Scene*> pool[3];  // 前戲 / 愛撫 / 主戲
        const auto collect = [&](bool includeNoRandom) {
            for (auto& p : pool) p.clear();
            for (const auto* s : usable) {
                if (s->transition || (s->noRandom && !includeNoRandom)) continue;
                if (s->category == Category::Foreplay) pool[0].push_back(s);
                if (s->category == Category::Stimulation) pool[1].push_back(s);
                if (s->category == Category::Intercourse) pool[2].push_back(s);
            }
        };
        collect(false);
        // 有些動畫包把所有場景都標成不參與隨機挑選：沒有別的可用時仍採用
        if (pool[1].empty() && pool[2].empty()) collect(true);
        for (auto& p : pool) std::shuffle(p.begin(), p.end(), rng);
        if (pool[1].empty() && pool[2].empty()) return std::nullopt;

        const auto take = [](const std::vector<const Scene*>& from, std::size_t n, const std::vector<std::string>& skip = {}) {
            std::vector<std::string> ids;
            for (const auto* s : from) {
                if (ids.size() == n) break;
                if (std::find(skip.begin(), skip.end(), s->id) == skip.end()) ids.push_back(s->id);
            }
            return ids;
        };

        // 最後階段：優先挑能讓所有人高潮的；沒有的話用多個場景輪流補齊
        const auto&              climaxPool = pool[2].empty() ? pool[1] : pool[2];
        const auto               count = climaxPool.front()->actors.size();
        std::vector<const Scene*> finals;
        for (const auto* s : climaxPool) {
            if (finals.size() == 2) break;
            if (unsatisfied({ s }, count).empty()) finals.push_back(s);
        }
        if (finals.empty()) {
            finals.push_back(climaxPool.front());
            for (const auto pos : unsatisfied(finals, count)) {
                for (const auto* p : { &pool[2], &pool[1] }) {
                    const auto it = std::find_if(p->begin(), p->end(), [pos](const Scene* s) { return s->actors[pos].canClimax(); });
                    if (it != p->end()) {
                        if (std::find(finals.begin(), finals.end(), *it) == finals.end()) finals.push_back(*it);
                        break;
                    }
                }
            }
        }
        std::vector<std::string> finalIds;
        for (const auto* s : finals) finalIds.push_back(s->id);

        AnimationSet set;
        set.name = english ? "Auto-generated" : "自動編排";
        const auto add = [&set](const char* name, float threshold, float from, float to, std::vector<std::string> scenes) {
            if (scenes.empty()) return;
            Stage st;
            st.name = name;
            st.threshold = threshold;
            st.speedFrom = from;
            st.speedTo = to;
            st.sceneSeconds = 25.0f;
            st.scenes = std::move(scenes);
            set.stages.push_back(std::move(st));
        };
        add(english ? "Foreplay" : "前戲", 0, 0.0f, 0.5f, take(pool[0], 2));
        add(english ? "Warm-up" : "愛撫", 12, 0.0f, 0.7f, take(pool[1], 2, finalIds));
        add(english ? "Main" : "主戲", 40, 0.1f, 0.7f, take(pool[2], 2, finalIds));
        add(english ? "Finale" : "衝刺", 72, 0.6f, 1.0f, finalIds);
        return set;
    }
}
