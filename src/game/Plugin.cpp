#include "game/App.h"
#include "game/UI.h"

namespace
{
    void onMessage(SKSE::MessagingInterface::Message* msg)
    {
        switch (msg->type) {
        case SKSE::MessagingInterface::kPostLoad:
            oad::ui::install();
            break;
        case SKSE::MessagingInterface::kDataLoaded:
            oad::App::get().onDataLoaded();
            break;
        case SKSE::MessagingInterface::kPreLoadGame:
            oad::App::get().onPreLoad();
            break;
        case SKSE::MessagingInterface::kSaveGame:
            oad::App::get().onSave();
            break;
        default:
            break;
        }
    }
}

SKSE_PLUGIN_LOAD(const SKSE::LoadInterface* skse)
{
    SKSE::Init(skse);
    return SKSE::GetMessagingInterface()->RegisterListener(onMessage);
}
