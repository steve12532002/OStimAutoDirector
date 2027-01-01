#pragma once
// 動作組、設定的資料結構與 JSON 存取
#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

namespace oad
{
    struct Stage
    {
        std::string              name;
        float                    threshold = 0.0f;      // 興奮度到達此值才進入本階段
        float                    sceneSeconds = 30.0f;  // 階段內有多個動畫時，每個播放多久
        float                    maxSeconds = 90.0f;    // 本階段最長時間（最後階段不適用）
        float                    speedFrom = 0.0f;      // 階段開始時的速度比例 0..1
        float                    speedTo = 1.0f;        // 階段結束時的速度比例 0..1
        bool                     shuffle = true;
        std::vector<std::string> scenes;
    };

    struct AnimationSet
    {
        std::string        name;
        bool               enabled = true;
        std::vector<Stage> stages;
    };

    enum class Metric
    {
        Highest,
        Average,
        Lowest
    };

    struct Settings
    {
        bool   english = false;
        bool   autoStart = true;          // OStim 場景開始後自動接手
        bool   respectScripted = true;    // 其他 MOD 鎖定操控的場景不自動接手
        float  startDelay = 5.0f;
        Metric metric = Metric::Highest;
        float  minStageSeconds = 10.0f;
        float  plateauSeconds = 25.0f;    // 興奮度停滯多久就推進
        bool   holdClimax = true;         // 進入最後階段前不讓角色高潮
        float  finalMaxSeconds = 150.0f;  // 最後階段超時
        bool   assistClimax = true;       // 超時後協助尚未高潮的角色
        float  afterglowSeconds = 6.0f;   // 全員高潮後到淡出之間的停留
        bool   resetExcitement = true;    // 新一組開始時興奮度歸零
        bool   controlSpeed = true;
        float  returnSeconds = 8.0f;      // 偏離編排後多久拉回
        bool   randomSets = true;         // false = 依清單順序
        bool   autoSets = true;           // 沒有可用的自訂組時自動編排
        bool   mixAutoSets = false;       // 有自訂組時也混入自動編排
        bool   allowStrapOn = false;
        // DirectInput 鍵碼
        std::uint32_t keyEditor = 0x44;   // F10
        std::uint32_t keyToggle = 0x57;   // F11
        std::uint32_t keyNextSet = 0xC7;  // Home
        std::uint32_t keyPrevScene = 0xC9;  // PageUp
        std::uint32_t keyNextScene = 0xD1;  // PageDown
    };

    bool loadSettings(const std::filesystem::path& file, Settings& out);
    bool saveSettings(const std::filesystem::path& file, const Settings& in);
    bool loadSets(const std::filesystem::path& file, std::vector<AnimationSet>& out);
    bool saveSets(const std::filesystem::path& file, const std::vector<AnimationSet>& in);

    void sanitize(Settings& s);
    void sanitize(AnimationSet& s);
}
