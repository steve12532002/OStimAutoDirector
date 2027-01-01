#pragma once
// 場景目錄：直接讀 OStim 的 scenes/actions JSON。此檔不依賴遊戲，可單獨測試。
#include <cstdint>
#include <filesystem>
#include <map>
#include <set>
#include <utility>
#include <string>
#include <unordered_map>
#include <vector>

namespace oad
{
    enum class Category
    {
        Idle,          // 無性行為標籤
        Foreplay,      // sensual / romantic
        Stimulation,   // sexual 但非 intercourse
        Intercourse,   // intercourse
        Climax         // cumshot 類，不參與自動編排
    };

    struct ActorInfo
    {
        std::uint32_t id = 0;
        bool          female = false;
        bool          schlong = false;
        bool          vampire = false;
        bool          beast = false;
        float         excitement = 0.0f;
        int           climaxes = 0;
    };

    struct SceneActor
    {
        std::string           type = "npc";
        std::string           sex;  // "male" / "female" / ""
        std::set<std::string> requirements;
        float                 stimulation = 0.0f;
        float                 maxStimulation = 0.0f;

        [[nodiscard]] bool canClimax() const { return stimulation > 0.0f && maxStimulation >= 100.0f; }
    };

    struct Scene
    {
        std::string              id;
        std::string              key;  // 小寫 id
        std::string              name;
        std::string              modpack;
        std::string              furniture = "none";
        bool                     transition = false;
        bool                     noRandom = false;
        int                      speeds = 0;
        std::vector<SceneActor>  actors;
        std::vector<std::string> actions;
        std::vector<std::string> tags;
        Category                 category = Category::Idle;
    };

    struct FitOptions
    {
        bool unrestricted = false;     // OStim MCM: unrestricted navigation
        bool intendedSexOnly = false;  // OStim MCM: intended sex only
        bool allowStrapOn = false;     // 在場有男性器官角色時，仍允許無男性器官者擔任該位置
    };

    std::string toLower(std::string s);

    // 判斷場景能否套用到目前這組角色；types 為目前場景的角色類型（空 = 全部視為 npc）
    bool fits(const Scene& scene, const std::vector<ActorInfo>& actors, const FitOptions& opt,
              const std::vector<std::string>& types = {});

    class Catalog
    {
    public:
        // root = Data/SKSE/Plugins/OStim
        void load(const std::filesystem::path& root);

        [[nodiscard]] const Scene* find(const std::string& id) const;
        [[nodiscard]] Scene*       find(const std::string& id);

        [[nodiscard]] const std::vector<Scene>& scenes() const { return _scenes; }
        [[nodiscard]] std::size_t               brokenFiles() const { return _broken; }

    private:
        struct Role
        {
            float                 stimulation = 0.0f;
            float                 maxStimulation = 100.0f;
            std::set<std::string> requirements;
        };
        struct Action
        {
            std::set<std::string> tags;
            Role                  actor, target, performer;
        };

        void loadActions(const std::filesystem::path& dir);
        void loadScenes(const std::filesystem::path& dir);

        std::unordered_map<std::string, Action>      _actions;
        std::unordered_map<std::string, std::string> _aliases;
        std::vector<Scene>                           _scenes;
        std::unordered_map<std::string, std::size_t> _index;
        std::size_t                                  _broken = 0;
    };
}
