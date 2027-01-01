#include "game/OStimBridge.h"

#include "OstimNG-API-Thread.h"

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
            if (const auto actor = RE::TESForm::LookupByID<RE::Actor>(in.formID)) {
                a.vampire = actor->HasKeywordByEditorID("Vampire"sv);
                a.beast = actor->HasKeywordByEditorID("IsBeastRace"sv);
            }
            s.actors.push_back(a);
        }
        s.valid = !s.actors.empty();
        return s;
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
