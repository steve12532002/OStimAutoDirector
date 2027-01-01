#pragma once
// 導演：純狀態機。輸入目前場景快照，輸出要下給 OStim 的指令。不依賴遊戲。
#include "core/Catalog.h"
#include "core/Model.h"

#include <functional>
#include <map>
#include <optional>
#include <random>
#include <set>
#include <utility>

namespace oad
{
    struct Snapshot
    {
        bool                   valid = false;
        std::string            scene;
        bool                   transition = false;
        bool                   inSequence = false;
        int                    speed = 0;
        int                    maxSpeed = 0;
        std::vector<ActorInfo> actors;
    };

    struct Command
    {
        enum class Type
        {
            Navigate,         // 優先走 OStim 的轉場動畫，無路徑時 OStim 會直接切換
            FadeTo,           // OStim 淡出黑幕後切換
            CutTo,            // 直接切換
            SetSpeed,
            HoldClimax,
            ReleaseClimax,
            TriggerClimax,
            ResetExcitement
        };
        Type          type{};
        std::string   scene;
        int           speed = 0;
        std::uint32_t actor = 0;
    };

    class Director
    {
    public:
        enum class Phase
        {
            Idle,
            Moving,
            Playing,
            Afterglow
        };
        using NextSet = std::function<std::optional<AnimationSet>()>;

        explicit Director(std::uint32_t seed = std::random_device{}()) : _rng(seed) {}

        Settings settings;
        NextSet  nextSet;  // 必須只回傳已過濾、可用於目前角色的組

        void start(const Snapshot& snap, std::optional<AnimationSet> first = std::nullopt, std::size_t stage = 0);
        void requestNextSet() { _skip = true; }
        void stop();  // 後續指令由下一次 takeCommands 取得
        void abandon();  // 場景已經不在了：不送任何指令

        void tick(const Snapshot& snap, float dt);

        [[nodiscard]] std::vector<Command> takeCommands() { return std::exchange(_out, {}); }

        [[nodiscard]] bool                active() const { return _phase != Phase::Idle; }
        [[nodiscard]] Phase               phase() const { return _phase; }
        [[nodiscard]] const AnimationSet& set() const { return _set; }
        [[nodiscard]] std::size_t         stage() const { return _stage; }
        [[nodiscard]] int                 round() const { return _round; }
        [[nodiscard]] float               metric() const { return _metric; }
        [[nodiscard]] const std::string&  target() const { return _target; }
        [[nodiscard]] bool                climaxed(const ActorInfo& a) const;
        [[nodiscard]] const std::set<std::string>& failedScenes() const { return _bad; }

    private:
        enum class Move
        {
            Navigate,
            Fade,
            Cut
        };

        bool  beginRound(const Snapshot& snap, AnimationSet set, std::size_t stage, Move how);
        bool  enterStage(std::size_t stage, Move how);
        bool  nextScene(Move how);
        void  move(std::string scene, Move how);
        void  arrive();
        void  nextRound(const Snapshot& snap);
        void  tickMoving(const Snapshot& snap, float dt);
        void  tickPlaying(const Snapshot& snap, float dt);
        void  tickSpeed(const Snapshot& snap, float dt);
        float computeMetric(const Snapshot& snap) const;
        bool  allClimaxed(const Snapshot& snap) const;
        bool  lastStage() const { return _stage + 1 >= _set.stages.size(); }
        void  release();

        Phase                        _phase = Phase::Idle;
        AnimationSet                 _set;
        std::size_t                  _stage = 0;
        int                          _round = 0;
        std::map<std::uint32_t, int> _base;  // 本輪開始時各角色的高潮次數
        std::set<std::string>        _bad;
        std::vector<std::string>     _bag;
        std::size_t                  _order = 0;
        std::string                  _target, _lastSeen;
        Move                         _how = Move::Navigate;
        bool                         _newStage = false, _held = false, _skip = false;
        float                        _moveT = 0, _stageT = 0, _sceneT = 0, _stallT = 0, _awayT = 0, _glowT = 0, _speedT = 0, _assistT = 0;
        float                        _best = 0, _metric = 0;
        std::vector<Command>         _out;
        std::mt19937                 _rng;
    };
}
