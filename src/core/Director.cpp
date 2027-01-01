#include "core/Director.h"

#include <algorithm>
#include <cmath>

namespace oad
{
    namespace
    {
        constexpr float kNavigateTimeout = 30.0f;  // 每次場景有變化就重新計時
        constexpr float kFadeTimeout = 15.0f;
        constexpr float kCutTimeout = 8.0f;
        constexpr float kSpeedInterval = 3.0f;
        constexpr float kAssistInterval = 10.0f;
        constexpr float kAfterglowBusyLimit = 20.0f;
        constexpr float kNearClimax = 92.0f;
    }

    bool Director::climaxed(const ActorInfo& a) const
    {
        const auto it = _base.find(a.id);
        return it != _base.end() && a.climaxes > it->second;
    }

    bool Director::allClimaxed(const Snapshot& snap) const
    {
        return !snap.actors.empty() && std::all_of(snap.actors.begin(), snap.actors.end(), [this](const ActorInfo& a) { return climaxed(a); });
    }

    // 已高潮的角色興奮度會掉回谷底，視為 100 才不會卡住推進
    float Director::computeMetric(const Snapshot& snap) const
    {
        if (snap.actors.empty()) return 0.0f;
        float hi = 0.0f, lo = 100.0f, sum = 0.0f;
        for (const auto& a : snap.actors) {
            const float e = climaxed(a) ? 100.0f : std::clamp(a.excitement, 0.0f, 100.0f);
            hi = std::max(hi, e);
            lo = std::min(lo, e);
            sum += e;
        }
        switch (settings.metric) {
        case Metric::Average:
            return sum / static_cast<float>(snap.actors.size());
        case Metric::Lowest:
            return lo;
        default:
            return hi;
        }
    }

    void Director::start(const Snapshot& snap, std::optional<AnimationSet> first, std::size_t stage)
    {
        if (!snap.valid) return;
        _round = 0;
        _bad.clear();
        _skip = false;
        if (!first && nextSet) first = nextSet();
        if (!first || !beginRound(snap, std::move(*first), stage, Move::Navigate)) {
            stop();
        }
    }

    void Director::release()
    {
        if (_held) {
            _out.push_back({ Command::Type::ReleaseClimax });
            _held = false;
        }
    }

    void Director::stop()
    {
        release();
        _phase = Phase::Idle;
        _target.clear();
    }

    void Director::abandon()
    {
        _held = false;
        _out.clear();
        _phase = Phase::Idle;
        _target.clear();
    }

    bool Director::beginRound(const Snapshot& snap, AnimationSet set, std::size_t stage, Move how)
    {
        _set = std::move(set);
        _base.clear();
        for (const auto& a : snap.actors) _base[a.id] = a.climaxes;
        ++_round;
        _skip = false;

        stage = _set.stages.empty() ? 0 : std::min(stage, _set.stages.size() - 1);
        // 先鎖住高潮，再歸零，避免換場途中觸發
        if (settings.holdClimax && stage + 1 < _set.stages.size()) {
            if (!_held) _out.push_back({ Command::Type::HoldClimax });
            _held = true;
        } else {
            release();
        }
        if (_round > 1 && settings.resetExcitement) {
            for (const auto& a : snap.actors) _out.push_back({ .type = Command::Type::ResetExcitement, .actor = a.id });
        }
        for (; stage < _set.stages.size(); ++stage) {
            if (enterStage(stage, how)) return true;
        }
        return false;
    }

    bool Director::enterStage(std::size_t stage, Move how)
    {
        const auto& scenes = _set.stages[stage].scenes;
        if (std::all_of(scenes.begin(), scenes.end(), [this](const std::string& s) { return _bad.contains(s); })) return false;
        _stage = stage;
        _bag.clear();
        _order = 0;
        _newStage = true;
        return nextScene(how);
    }

    bool Director::nextScene(Move how)
    {
        const auto&              st = _set.stages[_stage];
        std::vector<std::string> usable;
        for (const auto& s : st.scenes) {
            if (!_bad.contains(s)) usable.push_back(s);
        }
        if (usable.empty()) return false;
        if (!st.shuffle) {
            move(usable[_order++ % usable.size()], how);
            return true;
        }
        std::erase_if(_bag, [this](const std::string& s) { return _bad.contains(s); });
        if (_bag.empty()) {
            _bag = usable;
            std::shuffle(_bag.begin(), _bag.end(), _rng);
            if (_bag.size() > 1 && _bag.back() == _target) std::swap(_bag.front(), _bag.back());
        }
        auto pick = _bag.back();
        _bag.pop_back();
        move(std::move(pick), how);
        return true;
    }

    void Director::move(std::string scene, Move how)
    {
        _target = std::move(scene);
        _how = how;
        _moveT = 0;
        _awayT = 0;
        _lastSeen.clear();
        _phase = Phase::Moving;
        const auto type = how == Move::Fade ? Command::Type::FadeTo : how == Move::Cut ? Command::Type::CutTo : Command::Type::Navigate;
        _out.push_back({ .type = type, .scene = _target });
    }

    void Director::arrive()
    {
        _phase = Phase::Playing;
        _sceneT = 0;
        _awayT = 0;
        _speedT = kSpeedInterval;  // 抵達後立即套用速度
        if (_newStage) {
            _newStage = false;
            _stageT = 0;
            _stallT = 0;
            _assistT = 0;
            _best = _metric;
        }
    }

    void Director::nextRound(const Snapshot& snap)
    {
        // 候選組可能含失敗場景，最多試幾次
        for (int i = 0; i < 5; ++i) {
            auto set = nextSet ? nextSet() : std::nullopt;
            if (!set) break;
            if (beginRound(snap, std::move(*set), 0, Move::Fade)) return;
        }
        stop();
    }

    void Director::tick(const Snapshot& snap, float dt)
    {
        if (!active()) return;
        if (!snap.valid) {
            abandon();
            return;
        }
        for (const auto& a : snap.actors) _base.try_emplace(a.id, a.climaxes);
        _metric = computeMetric(snap);

        if (_skip) {
            nextRound(snap);
            return;
        }
        if (_phase != Phase::Afterglow && allClimaxed(snap)) {
            release();
            _phase = Phase::Afterglow;
            _glowT = 0;
        }
        switch (_phase) {
        case Phase::Afterglow:
            _glowT += dt;
            // 等 OStim 自己的高潮動畫播完，但不無限等
            if (_glowT >= settings.afterglowSeconds &&
                ((!snap.transition && !snap.inSequence) || _glowT >= settings.afterglowSeconds + kAfterglowBusyLimit)) {
                nextRound(snap);
            }
            break;
        case Phase::Moving:
            tickMoving(snap, dt);
            break;
        case Phase::Playing:
            tickPlaying(snap, dt);
            break;
        default:
            break;
        }
    }

    void Director::tickMoving(const Snapshot& snap, float dt)
    {
        const auto now = toLower(snap.scene);
        if (now == toLower(_target)) {
            arrive();
            return;
        }
        if (now != _lastSeen) {
            _lastSeen = now;
            _moveT = 0;
        }
        _moveT += dt;
        const float limit = _how == Move::Navigate ? kNavigateTimeout : _how == Move::Fade ? kFadeTimeout : kCutTimeout;
        if (_moveT < limit) return;

        if (_how != Move::Cut) {
            move(_target, Move::Cut);
            return;
        }
        _bad.insert(_target);
        if (nextScene(Move::Cut)) return;
        for (auto s = _stage + 1; s < _set.stages.size(); ++s) {
            if (enterStage(s, Move::Cut)) return;
        }
        nextRound(snap);
    }

    void Director::tickPlaying(const Snapshot& snap, float dt)
    {
        const bool busy = snap.transition || snap.inSequence;
        if (toLower(snap.scene) != toLower(_target)) {
            // 高潮動畫、手動切換或其他 MOD 切走：等一下再拉回
            if (!busy && (_awayT += dt) >= settings.returnSeconds) move(_target, Move::Navigate);
            return;
        }
        _awayT = 0;
        _stageT += dt;
        _sceneT += dt;
        _stallT = _metric > _best + 1.0f ? 0.0f : _stallT + dt;
        if (_stallT == 0.0f) _best = _metric;

        const auto& st = _set.stages[_stage];
        if (!lastStage()) {
            const auto& next = _set.stages[_stage + 1];
            if (_stageT >= settings.minStageSeconds &&
                (_metric >= next.threshold || _stageT >= st.maxSeconds || _stallT >= settings.plateauSeconds)) {
                for (auto s = _stage + 1; s < _set.stages.size(); ++s) {
                    if (enterStage(s, Move::Navigate)) return;
                }
                _set.stages.resize(_stage + 1);  // 後面都不可用：目前階段即為最後階段
            }
        }
        if (lastStage()) {
            if (_held && _stageT >= settings.minStageSeconds) release();
            if (settings.assistClimax && _stageT >= settings.finalMaxSeconds) {
                _assistT -= dt;
                if (_assistT <= 0) {
                    _assistT = kAssistInterval;
                    for (const auto& a : snap.actors) {
                        if (!climaxed(a)) _out.push_back({ .type = Command::Type::TriggerClimax, .actor = a.id });
                    }
                }
            }
        }
        const bool aboutTo = std::any_of(snap.actors.begin(), snap.actors.end(),
            [this](const ActorInfo& a) { return !climaxed(a) && a.excitement >= kNearClimax; });
        if (st.scenes.size() > 1 && _sceneT >= st.sceneSeconds && !(lastStage() && aboutTo)) {
            const auto before = _target;
            nextScene(Move::Navigate);
            if (_target == before) arrive();
            return;
        }
        tickSpeed(snap, dt);
    }

    void Director::tickSpeed(const Snapshot& snap, float dt)
    {
        if (!settings.controlSpeed || snap.maxSpeed <= 0 || (_speedT += dt) < kSpeedInterval) return;
        _speedT = 0;
        const auto& st = _set.stages[_stage];
        const float lo = st.threshold;
        const float hi = lastStage() ? 100.0f : std::max(_set.stages[_stage + 1].threshold, lo + 1.0f);
        float       e = 0.0f;
        for (const auto& a : snap.actors) {
            if (!climaxed(a)) e = std::max(e, a.excitement);
        }
        const float p = std::clamp((e - lo) / (hi - lo), 0.0f, 1.0f);
        const int   want = static_cast<int>(std::lround((st.speedFrom + (st.speedTo - st.speedFrom) * p) * static_cast<float>(snap.maxSpeed)));
        if (want != snap.speed) _out.push_back({ .type = Command::Type::SetSpeed, .speed = want });
    }
}
