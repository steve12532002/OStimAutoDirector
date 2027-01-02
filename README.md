# OStim Auto Director

Skyrim SE/AE 的 SKSE 插件：在遊戲內預覽、組合 OStim Standalone 的動畫，依興奮度自動推進階段；雙方都高潮後淡出，接著開始新的一組，直到場景被結束。

## 需求

- SKSE64、Address Library
- **OStim Standalone**，需含 Thread API（2026 年 2 月之後的版本；對照 7.5.2.1 原始碼開發）
- **SKSE Menu Framework 3**：編輯器與快速鍵需要它。沒裝時自動演出仍可運作，但沒有介面

不需要 esp，也沒有 Papyrus 腳本。

## 取得 DLL（擇一）

**A. 用 GitHub 編譯，不用裝開發工具**
1. 在 GitHub 建立一個 repository，把這個資料夾的全部內容推上去（包含隱藏的 `.github` 資料夾）。
2. 到 Actions 分頁等 `build` 完成，下載頁面底部的 `OStimAutoDirector`。
3. 把下載的 zip 直接用 MO2 或 Vortex 安裝。

**B. 在自己的電腦編譯**
1. 安裝 Git 與 Visual Studio 2022 以上，勾選「使用 C++ 的桌面開發」。
2. 在此資料夾開 PowerShell，執行 `powershell -ExecutionPolicy Bypass -File build.ps1`。
3. 安裝 `dist\OStimAutoDirector.zip`。

## SKSE Menu Framework 的設定

在它的設定中（預設 F1 開啟，Options > Open Settings）：
- 開啟 **Chinese** 字型範圍，並選一個含中文的字型，否則中文會變成問號。編輯器最上方可切換成 English。
- 關閉 **Blur Background**，否則預覽時畫面是模糊的。

## 使用方式

照平常的方式用 OStim 開始場景。預設 5 秒後自動接手；還沒建立動作組時，會從已安裝的動畫自動編排。

| 預設按鍵 | 功能 |
| --- | --- |
| F10 | 開關編輯器 |
| F11 | 開始 / 停止自動演出（停止後場景仍在，回到手動） |
| Home | 立刻淡出並換下一組 |
| PageUp / PageDown | 編輯器開啟時，預覽上一個 / 下一個動畫 |

按鍵可在「設定」分頁更改。要結束整個場景，用 OStim 自己的結束鍵。

### 編排一組動作

1. 「編排」分頁 > **新增動作組**，或 **依目前角色自動產生** 後再改。
2. 選一個階段，設定「進入門檻」。例如 0 / 35 / 70，表示興奮度到 35、70 時進入下一階段。
3. 到「動畫庫」搜尋，按 **預覽** 直接在角色身上看，按 **加入** 放進目前選的階段。
4. 回「編排」按 **從這個階段試播**。

一個階段可放多個動畫，會依設定的秒數輪播。勾選的動作組才會被自動演出選用；人數、性別或家具不合的動畫會自動略過。

想知道某個動畫為什麼不能用：在「動畫庫」取消「只顯示目前可用」，把滑鼠移到動畫名稱上。

### 推進規則

- 興奮度到達下一階段的門檻就推進；若停滯 25 秒或超過階段最長時間，也會推進（有些前戲動作的刺激值有上限，只看興奮度會卡住）。
- 進入最後階段前會暫時擋住高潮，讓整套動作能演完。可關閉。
- 全部角色在這一組都高潮後，停留 6 秒，以 OStim 的淡出切到新的一組，興奮度歸零。
- 最後階段超過 150 秒仍有人未高潮，會直接觸發其高潮，避免卡死。可關閉。

### 何時會停

OStim 場景結束（手動、其他 MOD、進入戰鬥、角色死亡）時立即停止，不會重新開場。由其他 MOD 鎖定操控的場景預設不接手。

## 會動到的 OStim 設定

OStim 預設會在男性高潮後結束場景，這與連續演出衝突。演出或預覽期間，插件會把「高潮後結束」的四個選項與自動變速暫時關閉，結束後還原成你的原值；存檔前也會先還原，不會寫進存檔。

## 檔案位置

`Data/SKSE/Plugins/OStimAutoDirector/` 的 `sets.json`（動作組，可分享）與 `settings.json`。用 MO2 時會出現在 Overwrite。
記錄檔：`Documents/My Games/Skyrim Special Edition/SKSE/OStimAutoDirector.log`。

## 限制

- 只處理含玩家的場景，不含 NPC 對 NPC。
- OStim 的淡出功能只對玩家場景有效，淡出長度由 OStim 決定。
- 角色類型與條件依 OStim 的 actor properties 判斷，生物動畫包自訂的條件也適用。
- 女性玩家若帶有 schlong，OStim 會把她排到第一個位置，生物動畫的位置可能因此對不上；這是 OStim 的排序規則。

## 授權

GPL-3.0。`extern/OstimNG-API-Thread.h` 來自 [OStimNG](https://github.com/VersuchDrei/OStimNG)（GPL-3.0）；`extern/SKSEMenuFramework.h` 來自 [SKSE-Menu-Framework-3-API](https://github.com/QTR-Modding/SKSE-Menu-Framework-3-API)（LGPL-2.1）。
