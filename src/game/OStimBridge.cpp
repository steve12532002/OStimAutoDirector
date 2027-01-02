#include "game/OStimBridge.h"

#include "OstimNG-API-Thread.h"

#include <fstream>
#include <nlohmann/json.hpp>

namespace oad::ostim
{
    namespace
    {
        constexpr std::uint32_t kPlayerThread = 0;
        constexpr auto          kPlugin = "OStim.esp"sv;

        // OStim.esp 內的 MCM GlobalVariable（見 OStim MCMTable.h）
        constexpr std::array<RE::FormID, 4> kEndOnClimax{ 0xE30, 0xDF9, 0xDFA, 0xDFB };
        constexpr RE::FormID                kAutoSpeed = 0xE1B;

        OstimNG_API::Thread::IThreadInterface* g_api = nullptr;
        std::atomic<bool>                      g_started{ false };
        std::atomic<bool>                      g_ended{ false };
        std::map<RE::FormID, float>            g_saved;

        // actor properties：OStim 借用 perk 的條件判斷角色的類型與能力，優先序為 perk 的 level
        struct ActorProperty
        {
            RE::BGSPerk*                perk = nullptr;
            std::string                 type;
            std::map<std::string, bool> requirements;
        };
        std::vector<ActorProperty> g_properties;

        void loadActorProperties()
        {
            g_properties.clear();
            const std::filesystem::path dir = "Data/SKSE/Plugins/OStim/actor properties";
            const auto                  data = RE::TESDataHandler::GetSingleton();
            std::error_code             ec;
            if (!data || !std::filesystem::is_directory(dir, ec)) return;

            for (auto it = std::filesystem::recursive_directory_iterator(dir, ec); !ec && it != std::filesystem::recursive_directory_iterator{}; it.increment(ec)) {
                if (it->path().extension() != ".json") continue;
                try {
                    std::ifstream in(it->path(), std::ios::binary);
                    const auto    j = nlohmann::json::parse(in);
                    const auto&   condition = j.at("condition");
                    const auto    id = static_cast<RE::FormID>(std::stoul(condition.at("formid").get<std::string>(), nullptr, 16));
                    ActorProperty p;
                    p.perk = data->LookupForm<RE::BGSPerk>(id, condition.at("mod").get<std::string>());
                    if (!p.perk) continue;  // 對應的 MOD 沒有啟用
                    if (const auto t = j.find("type"); t != j.end() && t->is_string()) p.type = toLower(t->get<std::string>());
                    if (const auto r = j.find("requirements"); r != j.end() && r->is_object()) {
                        for (const auto& [name, value] : r->items()) {
                            if (value.is_boolean()) p.requirements[toLower(name)] = value.get<bool>();
                        }
                    }
                    g_properties.push_back(std::move(p));
                } catch (const std::exception& e) {
                    logger::warn("skipped an unreadable actor property file: {}", e.what());
                }
            }
            std::stable_sort(g_properties.begin(), g_properties.end(),
                [](const ActorProperty& a, const ActorProperty& b) { return a.perk->data.level > b.perk->data.level; });
            logger::info("{} actor property files", g_properties.size());
        }

        // 回呼時 OStim 可能持有自己的鎖：這裡絕不能回呼 OStim 或等待任何鎖
        void onThreadEvent(OstimNG_API::Thread::ThreadEvent type, std::uint32_t threadID, void*)
        {
            if (threadID != kPlayerThread) return;
            if (type == OstimNG_API::Thread::ThreadEvent::ThreadStarted) g_started = true;
            if (type == OstimNG_API::Thread::ThreadEvent::ThreadEnded) g_ended = true;
        }

        template <class... Args>
        void papyrus(const char* script, const char* function, Args... args)
        {
            const auto skyrimVM = RE::SkyrimVM::GetSingleton();
            const auto vm = skyrimVM ? skyrimVM->GetVMRuntimeData().impl : nullptr;
            if (!vm) return;
            RE::BSTSmartPointer<RE::BSScript::IStackCallbackFunctor> callback;
            const auto                                               packed = RE::MakeFunctionArguments(std::move(args)...);
            if (!vm->DispatchStaticCall(script, function, packed, callback)) {
                logger::warn("Papyrus call {}.{} was not accepted", script, function);
            }
        }

        RE::TESGlobal* global(RE::FormID id)
        {
            const auto data = RE::TESDataHandler::GetSingleton();
            return data ? data->LookupForm<RE::TESGlobal>(id, kPlugin) : nullptr;
        }

        void zero(RE::FormID id)
        {
            if (const auto g = global(id); g && g->value != 0.0f) {
                g_saved.insert_or_assign(id, g->value);  // 中途在 MCM 改過就以新值為準
                g->value = 0.0f;
            }
        }

        void restore(RE::FormID id)
        {
            const auto it = g_saved.find(id);
            if (it == g_saved.end()) return;
            if (const auto g = global(id); g && g->value == 0.0f) g->value = it->second;
            g_saved.erase(it);
        }
    }

    bool init()
    {
        g_api = OstimNG_API::Thread::GetAPI("OStimAutoDirector", REL::Version{ 1, 0, 0, 0 });
        if (!g_api) return false;
        g_api->RegisterEventCallback(&onThreadEvent, nullptr);
        loadActorProperties();
        return true;
    }

    bool available() { return g_api != nullptr; }
    bool consumeStarted() { return g_started.exchange(false); }
    bool consumeEnded() { return g_ended.exchange(false); }
    bool playerThreadRunning() { return g_api && g_api->IsThreadValid(kPlayerThread); }
    bool autoMode() { return g_api && g_api->IsAutoMode(kPlayerThread); }
    bool controlLocked() { return g_api && g_api->IsPlayerControlDisabled(kPlayerThread); }
    bool unrestricted() { return g_api && g_api->IsUnrestrictedNavigation(); }
    bool intendedSexOnly() { return g_api && g_api->IsIntendedSexOnly(); }

    Snapshot snapshot()
    {
        Snapshot s;
        if (!playerThreadRunning()) return s;
        const auto scene = g_api->GetCurrentSceneID(kPlayerThread);
        if (!scene || !*scene) return s;  // 仍在啟動中

        s.scene = scene;
        s.transition = g_api->IsTransition(kPlayerThread);
        s.inSequence = g_api->IsInSequence(kPlayerThread);
        s.speed = g_api->GetCurrentSpeed(kPlayerThread);
        s.maxSpeed = g_api->GetMaxSpeed(kPlayerThread);

        std::array<OstimNG_API::Thread::ActorData, 16> buffer{};
        const auto                                     count = g_api->GetActors(kPlayerThread, buffer.data(), static_cast<std::uint32_t>(buffer.size()));
        for (std::uint32_t i = 0; i < count; ++i) {
            const auto& in = buffer[i];
            ActorInfo   a;
            a.id = in.formID;
            a.female = in.isFemale;
            a.schlong = in.hasSchlong;
            a.excitement = in.excitement;
            a.climaxes = in.timesClimaxed;
            s.actors.push_back(std::move(a));
        }
        s.valid = !s.actors.empty();
        return s;
    }

    void readTraits(std::vector<ActorInfo>& actors)
    {
        for (auto& a : actors) {
            a.type.clear();
            a.requirements.clear();
            const auto actor = RE::TESForm::LookupByID<RE::Actor>(a.id);
            if (!actor) continue;
            std::set<std::string> decided;  // 優先序高的先決定，之後的不再覆蓋
            for (const auto& p : g_properties) {
                if (!p.perk->perkConditions.IsTrue(actor, actor)) continue;
                if (a.type.empty()) a.type = p.type;
                for (const auto& [name, value] : p.requirements) {
                    if (decided.insert(name).second && value) a.requirements.insert(name);
                }
            }
        }
    }

    bool hasChildActor()
    {
        std::array<OstimNG_API::Thread::ActorData, 16> buffer{};
        const auto count = g_api ? g_api->GetActors(kPlayerThread, buffer.data(), static_cast<std::uint32_t>(buffer.size())) : 0u;
        for (std::uint32_t i = 0; i < count; ++i) {
            const auto actor = RE::TESForm::LookupByID<RE::Actor>(buffer[i].formID);
            if (!actor || actor->IsChild()) return true;
        }
        return false;
    }

    std::size_t usableScenes(std::size_t capacity, const std::function<void(const char*, const char*)>& fn)
    {
        // SearchScenes 會直接使用 OStim 目前的玩家場景，必須先確認場景已就緒
        if (!playerThreadRunning() || !g_api->GetCurrentSceneID(kPlayerThread)) return 0;
        std::vector<OstimNG_API::Thread::SceneSearchResult> buffer(capacity);
        const auto count = g_api->SearchScenes("", buffer.data(), static_cast<std::uint32_t>(buffer.size()));
        for (std::uint32_t i = 0; i < count; ++i) fn(buffer[i].sceneId, buffer[i].name);
        return count;
    }

    void stopAutoMode() { papyrus("OThread", "StopAutoMode", std::int32_t{ 0 }); }

    void execute(const Command& c)
    {
        if (!playerThreadRunning()) return;
        constexpr std::int32_t thread = 0;
        const auto             actor = c.actor ? RE::TESForm::LookupByID<RE::Actor>(c.actor) : nullptr;
        switch (c.type) {
        case Command::Type::Navigate:
            papyrus("OThread", "NavigateTo", thread, RE::BSFixedString(c.scene));
            break;
        case Command::Type::FadeTo:
            papyrus("OThread", "WarpTo", thread, RE::BSFixedString(c.scene), true);
            break;
        case Command::Type::CutTo:
            papyrus("OThread", "WarpTo", thread, RE::BSFixedString(c.scene), false);
            break;
        case Command::Type::SetSpeed:
            (void)g_api->SetSpeed(kPlayerThread, c.speed);
            break;
        case Command::Type::HoldClimax:
            papyrus("OThread", "StallClimax", thread);
            break;
        case Command::Type::ReleaseClimax:
            papyrus("OThread", "PermitClimax", thread, false);
            break;
        case Command::Type::TriggerClimax:
            if (actor) papyrus("OActor", "Climax", actor, false);
            break;
        case Command::Type::ResetExcitement:
            if (actor) papyrus("OActor", "SetExcitement", actor, 0.0f);
            break;
        }
    }

    void overrideSettings(bool keepRunning, bool ownSpeed)
    {
        for (const auto id : kEndOnClimax) keepRunning ? zero(id) : restore(id);
        ownSpeed ? zero(kAutoSpeed) : restore(kAutoSpeed);
    }

    void restoreSettings()
    {
        for (const auto id : kEndOnClimax) restore(id);
        restore(kAutoSpeed);
    }

    void forgetSettings() { g_saved.clear(); }
}
