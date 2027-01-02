#pragma once
// 與 OStim 溝通的唯一出入口。除 init 外都在遊戲主執行緒呼叫。
#include "core/Director.h"

namespace oad::ostim
{
    bool init();  // kDataLoaded 後呼叫；false = OStim 不存在或版本太舊
    bool available();

    // 由 OStim 的執行緒觸發，只設旗標
    bool consumeStarted();
    bool consumeEnded();

    bool        playerThreadRunning();
    Snapshot    snapshot();
    void        readTraits(std::vector<ActorInfo>& actors);  // 填入角色類型與條件（較慢，只在需要時呼叫）
    bool        autoMode();
    bool        controlLocked();  // 其他 MOD 鎖定了玩家操控
    bool        unrestricted();
    bool        intendedSexOnly();
    bool        hasChildActor();
    std::size_t usableScenes(std::size_t capacity, const std::function<void(const char* id, const char* name)>& fn);

    void execute(const Command& c);
    void stopAutoMode();

    // 演出期間暫時關閉 OStim「高潮後結束場景」與自動變速，結束後還原使用者原值
    void overrideSettings(bool keepRunning, bool ownSpeed);
    void restoreSettings();
    void forgetSettings();  // 讀檔後遊戲已自行還原，丟棄記錄
}
