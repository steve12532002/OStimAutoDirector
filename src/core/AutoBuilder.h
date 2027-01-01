#pragma once
#include "core/Catalog.h"
#include "core/Model.h"

#include <optional>
#include <random>

namespace oad
{
    // 從可用場景自動編排一組：前戲 → 愛撫 → 主戲 → 衝刺
    std::optional<AnimationSet> buildSet(const std::vector<const Scene*>& usable, std::mt19937& rng, bool english);

    // 這些場景無法讓哪些角色位置達到高潮（回傳位置索引）
    std::vector<std::size_t> unsatisfied(const std::vector<const Scene*>& scenes, std::size_t actorCount);
}
