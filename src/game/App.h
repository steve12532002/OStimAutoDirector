#pragma once
#include "core/AutoBuilder.h"
#include "core/Catalog.h"
#include "core/Director.h"
#include "core/Model.h"

namespace oad
{
    // 所有狀態集中於此。遊戲主執行緒跑 tick，介面在繪圖執行緒讀寫，兩者都先取得 mutex。
    class App
    {
    public:
        static App& get();

        std::mutex mutex;

        Settings                  settings;
        std::vector<AnimationSet> sets;
        Catalog                   catalog;
        Director                  director;
        bool                      catalogReady = false;
        bool                      dirty = false;       // 有未存檔的變更
        std::chrono::steady_clock::time_point editorSeen{};  // 編輯器最後一次繪製的時間
        bool                      threadRunning = false;
        std::size_t               actorCount = 0;
        Snapshot                  last;
        std::string               previewing;
        std::string               message;  // 最近一則狀態訊息
        std::unordered_set<std::string> usable;  // 目前角色與家具可用的場景（小寫 id）
        std::unordered_set<std::string> offered;  // OStim 依人數與家具初步篩過的場景
        std::vector<ActorInfo>          cast;     // 目前角色，含類型與條件
        FitOptions                      fitOptions;
        std::uint32_t                   usableVersion = 0;

        void onDataLoaded();
        void onPreLoad();
        void onSave();

        // 以下皆需先持有 mutex；實際動作於下一次 tick 在主執行緒執行
        void post(std::function<void()> fn) { _queue.push_back(std::move(fn)); }
        void toggleDirector();
        void play(AnimationSet set, std::size_t stage);
        void preview(std::string scene);
        void nextSet();
        void changeSpeed(int delta);
        void autoBuild();
        void refreshUsable() { _usableStale = true; }

        [[nodiscard]] bool                      editorOpen() const { return std::chrono::steady_clock::now() - editorSeen < 1s; }
        [[nodiscard]] const char*               tr(const char* zh, const char* en) const { return settings.english ? en : zh; }
        [[nodiscard]] std::vector<const Scene*> usableList() const;
        // 濾掉目前不可用的場景；最後階段整段不可用時回傳 nullopt
        [[nodiscard]] std::optional<AnimationSet> resolve(const AnimationSet& set) const;

    private:
        void tick();
        void updateUsable();
        void begin(std::optional<AnimationSet> set, std::size_t stage);
        void flush();
        void endThread();
        void save();
        void notify(std::string text);

        std::optional<AnimationSet> pickNext();

        std::vector<std::function<void()>>    _queue;
        std::chrono::steady_clock::time_point _lastTick{};
        float                                 _threadAge = 0, _autoModeT = 0, _saveT = 0, _guardPause = 0;
        bool                                  _autoTried = false, _usableStale = true, _wasActive = false;
        std::string                           _usableFor, _lastSummary;
        std::size_t                           _cursor = 0;
        std::string                           _lastSet;
        std::mt19937                          _rng{ std::random_device{}() };
    };
}
