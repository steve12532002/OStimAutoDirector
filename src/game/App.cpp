#include "game/App.h"

#include "game/OStimBridge.h"

namespace oad
{
    namespace
    {
        const std::filesystem::path kDir = "Data/SKSE/Plugins/OStimAutoDirector";
        const std::filesystem::path kOStim = "Data/SKSE/Plugins/OStim";
        constexpr float             kMinThreadAge = 1.5f;
    }

    App& App::get()
    {
        static App app;
        return app;
    }

    void App::onDataLoaded()
    {
        {
            std::scoped_lock l(mutex);
            loadSettings(kDir / "settings.json", settings);
            if (!loadSets(kDir / "sets.json", sets)) {
                std::error_code ec;
                if (std::filesystem::exists(kDir / "sets.json", ec)) {
                    // 檔案壞了：保留一份，避免之後存檔覆蓋掉
                    std::filesystem::copy_file(kDir / "sets.json", kDir / "sets.broken.json", std::filesystem::copy_options::overwrite_existing, ec);
                    logger::error("sets.json could not be parsed; kept a copy as sets.broken.json");
                }
            }
            director.nextSet = [this] { return pickNext(); };
        }
        if (!ostim::init()) {
            std::scoped_lock l(mutex);
            message = tr("找不到 OStim Standalone，或版本過舊（需含 Thread API 的版本）", "OStim Standalone not found, or too old (Thread API required)");
            logger::error("OStim thread API unavailable");
        }

        std::thread([this] {
            Catalog c;
            try {
                c.load(kOStim);
            } catch (const std::exception& e) {
                logger::error("scene scan failed: {}", e.what());
            }
            logger::info("{} scenes, {} unreadable files", c.scenes().size(), c.brokenFiles());
            std::scoped_lock l(mutex);
            catalog = std::move(c);
            catalogReady = true;
            _usableStale = true;
            ++usableVersion;
        }).detach();

        std::thread([this] {
            static std::atomic<bool> queued{ false };
            for (;;) {
                std::this_thread::sleep_for(250ms);
                if (queued.exchange(true)) continue;
                SKSE::GetTaskInterface()->AddTask([this] {
                    tick();
                    queued = false;
                });
            }
        }).detach();
    }

    void App::onPreLoad()
    {
        std::scoped_lock l(mutex);
        director.abandon();
        ostim::restoreSettings();
        ostim::forgetSettings();
        endThread();
    }

    void App::onSave()
    {
        // 存檔會寫入 GlobalVariable：先還原使用者原值，存完再套用
        std::scoped_lock l(mutex);
        ostim::restoreSettings();
        _guardPause = 3.0f;
    }

    void App::notify(std::string text)
    {
        logger::info("{}", text);
        message = std::move(text);
    }

    void App::save()
    {
        const bool ok = saveSettings(kDir / "settings.json", settings) && saveSets(kDir / "sets.json", sets);
        dirty = false;
        if (!ok) notify(tr("存檔失敗：無法寫入 OStimAutoDirector 資料夾", "Save failed: cannot write to the OStimAutoDirector folder"));
    }

    void App::endThread()
    {
        threadRunning = false;
        actorCount = 0;
        last = {};
        previewing.clear();
        usable.clear();
        offered.clear();
        cast.clear();
        ++usableVersion;
        _usableStale = true;
        _usableFor.clear();
        _threadAge = 0;
        _autoTried = false;
        _wasActive = false;
    }

    void App::tick()
    {
        std::scoped_lock l(mutex);
        const auto  now = std::chrono::steady_clock::now();
        const float dt = std::clamp(std::chrono::duration<float>(now - _lastTick).count(), 0.0f, 0.5f);
        _lastTick = now;

        if (dirty && (_saveT += dt) > 3.0f) {
            _saveT = 0;
            save();
        }

        // 順序重要：OStim 換人時會先結束舊場景再開新場景
        if (ostim::consumeEnded()) {
            director.abandon();
            ostim::restoreSettings();
            endThread();
        }
        if (ostim::consumeStarted()) {
            _threadAge = 0;
            _autoTried = false;
        }
        if (!ostim::playerThreadRunning()) {
            if (threadRunning) {
                director.abandon();
                ostim::restoreSettings();
                endThread();
            }
            _queue.clear();
            return;
        }
        threadRunning = true;

        const auto ui = RE::UI::GetSingleton();
        const auto main = RE::Main::GetSingleton();
        if (!ui || ui->GameIsPaused() || (main && main->GetRuntimeData().freezeTime)) return;

        _threadAge += dt;
        last = ostim::snapshot();
        actorCount = last.actors.size();
        if (!last.valid || _threadAge < kMinThreadAge || !catalogReady) return;

        if (ostim::hasChildActor()) {  // OStim 本身就會擋，這裡再確認一次
            director.abandon();
            ostim::restoreSettings();
            _queue.clear();
            return;
        }

        updateUsable();
        for (auto& fn : std::exchange(_queue, {})) fn();

        if (settings.autoStart && !_autoTried && !director.active() && _threadAge >= settings.startDelay &&
            !last.inSequence && !last.transition) {  // 等 OStim 的開場動畫或指定序列播完
            _autoTried = true;
            if (settings.respectScripted && ostim::controlLocked()) {
                notify(tr("此場景由其他 MOD 控制，未自動接手", "Scene is controlled by another mod; not taking over"));
            } else if (previewing.empty()) {
                begin(std::nullopt, 0);
            }
        }

        director.settings = settings;
        director.tick(last, dt);

        if (director.active()) {
            _autoModeT -= dt;
            if (_autoModeT <= 0 && ostim::autoMode()) {
                ostim::stopAutoMode();
                _autoModeT = 2.0f;
            }
        }
        // 預覽時也避免高潮讓場景結束
        if (_guardPause > 0) {
            _guardPause -= dt;
        } else if (director.active() || editorOpen() || !previewing.empty()) {
            ostim::overrideSettings(true, director.active() && settings.controlSpeed);
        } else {
            ostim::restoreSettings();
        }
        flush();

        if (_wasActive && !director.active() && previewing.empty()) notify(tr("自動演出已停止", "Auto-play stopped"));
        _wasActive = director.active();
    }

    void App::flush()
    {
        for (const auto& c : director.takeCommands()) {
            logger::debug("command {} scene={} speed={} actor={:X}", static_cast<int>(c.type), c.scene, c.speed, c.actor);
            ostim::execute(c);
        }
    }

    void App::updateUsable()
    {
        // 角色組成改變時重新計算
        std::string who;
        for (const auto& a : last.actors) who += std::to_string(a.id) + (a.schlong ? "s," : ",");
        if (!_usableStale && who == _usableFor) return;
        _usableStale = false;
        _usableFor = who;

        cast = last.actors;
        ostim::readTraits(cast);
        fitOptions = { ostim::unrestricted(), ostim::intendedSexOnly(), settings.allowStrapOn };
        usable.clear();
        offered.clear();
        std::map<std::string, int> rejected;
        // OStim 先依人數與家具過濾，再由我們檢查角色條件
        ostim::usableScenes(catalog.scenes().size() + 256, [&](const char* id, const char* name) {
            const auto s = id ? catalog.find(id) : nullptr;
            if (!s) return;
            if (name && *name) s->name = name;  // OStim 已翻譯的名稱
            offered.insert(s->key);
            const auto m = mismatch(*s, cast, fitOptions);
            if (m.kind == Mismatch::Kind::None) {
                usable.insert(s->key);
            } else {
                ++rejected[std::to_string(static_cast<int>(m.kind)) + "/actor" + std::to_string(m.actor) + "/" + m.detail];
            }
        });

        std::string summary;
        for (const auto& a : cast) {
            summary += std::format(" [{:X} type='{}' female={} schlong={}", a.id, a.type, a.female, a.schlong);
            for (const auto& r : a.requirements) summary += " " + r;
            summary += "]";
        }
        summary += std::format(" offered={} usable={}", offered.size(), usable.size());
        for (const auto& [why, n] : rejected) summary += std::format(" | {} x{}", why, n);
        if (summary != _lastSummary) {  // 供回報問題時查看
            logger::info("actors:{}", summary);
            _lastSummary = summary;
        }
        ++usableVersion;
    }

    std::vector<const Scene*> App::usableList() const
    {
        std::vector<const Scene*> out;
        for (const auto& s : catalog.scenes()) {
            if (usable.contains(s.key) && !director.failedScenes().contains(s.id)) out.push_back(&s);
        }
        return out;
    }

    std::optional<AnimationSet> App::resolve(const AnimationSet& set) const
    {
        AnimationSet out{ set.name, set.enabled, {} };
        for (std::size_t i = 0; i < set.stages.size(); ++i) {
            auto stage = set.stages[i];
            std::erase_if(stage.scenes, [this](const std::string& id) { return !usable.contains(toLower(id)); });
            if (!stage.scenes.empty()) {
                out.stages.push_back(std::move(stage));
            } else if (i + 1 == set.stages.size()) {
                return std::nullopt;
            }
        }
        if (out.stages.empty()) return std::nullopt;
        return out;
    }

    std::optional<AnimationSet> App::pickNext()
    {
        _usableStale = true;  // 家具可能已更換
        updateUsable();

        std::vector<AnimationSet> candidates;
        for (const auto& s : sets) {
            if (!s.enabled) continue;
            if (auto r = resolve(s)) candidates.push_back(std::move(*r));
        }
        if (candidates.empty() ? settings.autoSets : settings.mixAutoSets) {
            if (auto a = buildSet(usableList(), _rng, settings.english)) candidates.push_back(std::move(*a));
        }
        if (candidates.empty()) {
            notify(tr("沒有適合目前角色與家具的動作組", "No animation set fits the current actors and furniture"));
            return std::nullopt;
        }
        std::size_t pick = 0;
        if (settings.randomSets) {
            pick = std::uniform_int_distribution<std::size_t>(0, candidates.size() - 1)(_rng);
            if (candidates.size() > 1 && candidates[pick].name == _lastSet) pick = (pick + 1) % candidates.size();
        } else {
            pick = _cursor++ % candidates.size();
        }
        _lastSet = candidates[pick].name;
        return std::move(candidates[pick]);
    }

    void App::begin(std::optional<AnimationSet> set, std::size_t stage)
    {
        previewing.clear();
        director.settings = settings;
        director.start(last, std::move(set), stage);
        if (director.active()) notify(std::string(tr("開始演出：", "Playing: ")) + director.set().name);
    }

    void App::toggleDirector()
    {
        post([this] {
            if (director.active()) {
                director.stop();
            } else {
                begin(std::nullopt, 0);
            }
        });
    }

    void App::play(AnimationSet set, std::size_t stage)
    {
        post([this, set = std::move(set), stage] {
            auto r = resolve(set);
            if (!r) {
                notify(tr("此組的最後階段沒有適合目前角色與家具的動畫", "The last stage of this set has no scene for the current actors and furniture"));
                return;
            }
            // 被濾掉的階段會讓索引位移，改用門檻值對應
            std::size_t at = 0;
            if (stage < set.stages.size()) {
                while (at + 1 < r->stages.size() && r->stages[at].threshold < set.stages[stage].threshold) ++at;
            }
            begin(std::move(r), at);
        });
    }

    void App::preview(std::string scene)
    {
        post([this, scene = std::move(scene)] {
            if (!usable.contains(toLower(scene))) {
                notify(tr("這個動畫不適合目前的角色或家具", "This scene does not fit the current actors or furniture"));
                return;
            }
            if (director.active()) {
                director.stop();
                flush();
            }
            if (ostim::autoMode()) ostim::stopAutoMode();
            previewing = scene;
            ostim::execute({ .type = Command::Type::CutTo, .scene = scene });
        });
    }

    void App::nextSet()
    {
        post([this] {
            if (director.active()) {
                director.requestNextSet();
            } else {
                begin(std::nullopt, 0);
            }
        });
    }

    void App::changeSpeed(int delta)
    {
        post([this, delta] {
            const int want = std::clamp(last.speed + delta, 0, std::max(last.maxSpeed, 0));
            if (want != last.speed) ostim::execute({ .type = Command::Type::SetSpeed, .speed = want });
        });
    }

    void App::autoBuild()
    {
        post([this] {
            if (auto s = buildSet(usableList(), _rng, settings.english)) {
                s->name += " " + std::to_string(sets.size() + 1);
                sets.push_back(std::move(*s));
                dirty = true;
            } else {
                notify(tr("目前的角色與家具沒有足夠的動畫可編排", "Not enough scenes for the current actors and furniture"));
            }
        });
    }
}
