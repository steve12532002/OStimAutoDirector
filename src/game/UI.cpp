#include "game/UI.h"

#include "game/App.h"

#include "SKSEMenuFramework.h"

namespace ImGui = ImGuiMCP;

namespace oad::ui
{
    namespace
    {
        constexpr std::size_t kMaxRows = 300;

        SKSEMenuFramework::Model::WindowInterface* g_window = nullptr;

        // 介面狀態（皆在持有 App::mutex 時存取）
        std::array<char, 128>     g_search{};
        int                       g_category = 0;
        bool                      g_onlyUsable = true;
        std::string               g_filterKey;
        std::vector<std::string>  g_filtered;
        std::size_t               g_set = 0;
        std::size_t               g_stage = 0;
        std::uint32_t*            g_capture = nullptr;  // 等待使用者按下新按鍵

        App& app() { return App::get(); }
        const char* T(const char* zh, const char* en) { return app().tr(zh, en); }

        void tip(const char* text)
        {
            if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", text);
        }

        bool inputText(const char* label, std::string& value)
        {
            std::array<char, 128> buf{};
            value.copy(buf.data(), buf.size() - 1);
            if (!ImGui::InputText(label, buf.data(), buf.size())) return false;
            value = buf.data();
            return true;
        }

        const char* categoryName(Category c)
        {
            switch (c) {
            case Category::Foreplay:
                return T("前戲", "Foreplay");
            case Category::Stimulation:
                return T("愛撫", "Stimulation");
            case Category::Intercourse:
                return T("主戲", "Intercourse");
            case Category::Climax:
                return T("高潮", "Climax");
            default:
                return T("一般", "Idle");
            }
        }

        std::string sceneLabel(const std::string& id)
        {
            const auto s = app().catalog.find(id);
            if (!s) return id + T("（未安裝）", " (missing)");
            return s->name.empty() || s->name[0] == '$' ? s->id : s->name;
        }

        // 為什麼這個動畫現在不能用
        std::string whyNot(const Scene& s)
        {
            auto& a = app();
            if (!a.threadRunning || a.usable.contains(s.key)) return {};
            const auto m = mismatch(s, a.cast, a.fitOptions);
            const auto who = std::string(T("第 ", "Actor ")) + std::to_string(m.actor + 1) + T(" 位角色：", ": ");
            switch (m.kind) {
            case Mismatch::Kind::ActorCount:
                return T("人數不同，需要 ", "Needs this many actors: ") + m.detail;
            case Mismatch::Kind::Type: {
                const auto have = m.actor < a.cast.size() ? a.cast[m.actor].type : std::string{};
                return who + T("需要類型 ", "needs type ") + m.detail + T("，目前是 ", ", is ") + (have.empty() ? "-" : have);
            }
            case Mismatch::Kind::Sex:
                return who + T("需要性別 ", "needs sex ") + m.detail;
            case Mismatch::Kind::Requirement:
                return who + T("缺少條件 ", "lacks requirement ") + m.detail;
            case Mismatch::Kind::StrapOn:
                return who + T("需以道具擔任（可在設定中允許）", "would need a strap-on (can be allowed in Settings)");
            default:
                return T("家具不合", "Furniture does not match");
            }
        }

        void updateFilter()
        {
            auto&             a = app();
            const std::string search = toLower(g_search.data());
            const bool        onlyUsable = g_onlyUsable && a.threadRunning;  // 沒有場景時列出全部供瀏覽
            const auto        key = search + "|" + std::to_string(g_category) + (onlyUsable ? "u" : "a") + std::to_string(a.usableVersion);
            if (key == g_filterKey) return;
            g_filterKey = key;
            g_filtered.clear();
            for (const auto& s : a.catalog.scenes()) {
                if (s.transition) continue;
                if (g_category > 0 && static_cast<int>(s.category) != g_category - 1) continue;
                if (onlyUsable && !a.usable.contains(s.key)) continue;
                if (!search.empty()) {
                    std::string hay = s.key + " " + toLower(s.name) + " " + toLower(s.modpack);
                    for (const auto& x : s.actions) hay += " " + x;
                    for (const auto& x : s.tags) hay += " " + x;
                    if (hay.find(search) == std::string::npos) continue;
                }
                g_filtered.push_back(s.id);
            }
        }

        void stepPreview(int dir)
        {
            updateFilter();
            if (g_filtered.empty()) return;
            const auto it = std::find(g_filtered.begin(), g_filtered.end(), app().previewing);
            const auto n = static_cast<std::ptrdiff_t>(g_filtered.size());
            const auto at = it == g_filtered.end() ? (dir > 0 ? 0 : n - 1) : (it - g_filtered.begin() + dir + n) % n;
            app().preview(g_filtered[static_cast<std::size_t>(at)]);
        }

        AnimationSet* currentSet()
        {
            auto& sets = app().sets;
            if (sets.empty()) return nullptr;
            g_set = std::min(g_set, sets.size() - 1);
            auto& s = sets[g_set];
            if (!s.stages.empty()) g_stage = std::min(g_stage, s.stages.size() - 1);
            return &s;
        }

        void needScene()
        {
            if (!app().threadRunning) {
                ImGui::TextWrapped("%s", T("請先用 OStim 開始一個場景，才能預覽或播放。", "Start a scene with OStim first to preview or play."));
            }
        }

        // ---------------------------------------------------------------- 播放
        void tabPlay()
        {
            auto& a = app();
            auto& d = a.director;
            needScene();
            ImGui::BeginDisabled(!a.threadRunning);
            if (ImGui::Button(d.active() ? T("停止自動演出", "Stop auto-play") : T("開始自動演出", "Start auto-play"))) a.toggleDirector();
            ImGui::SameLine();
            if (ImGui::Button(T("淡出並換下一組", "Fade to next set"))) a.nextSet();
            ImGui::EndDisabled();
            ImGui::Separator();

            if (d.active()) {
                const auto& set = d.set();
                const auto  target = sceneLabel(d.target());
                ImGui::Text("%s: %s   (%s %d)", T("動作組", "Set"), set.name.c_str(), T("第幾組", "round"), d.round());
                ImGui::Text("%s: %s", T("動畫", "Scene"), target.c_str());
                for (std::size_t i = 0; i < set.stages.size(); ++i) {
                    const auto& st = set.stages[i];
                    ImGui::Text("%s %d. %s  (>= %.0f)", i == d.stage() ? ">>" : "  ", static_cast<int>(i + 1), st.name.c_str(), static_cast<double>(st.threshold));
                }
                if (d.phase() == Director::Phase::Afterglow) ImGui::Text("%s", T("全員已高潮，準備換組…", "Everyone climaxed; changing set..."));
            } else {
                ImGui::Text("%s", T("目前未在自動演出", "Auto-play is not running"));
            }
            ImGui::Separator();
            for (const auto& ac : a.last.actors) {
                const auto form = RE::TESForm::LookupByID<RE::Actor>(ac.id);
                ImGui::Text("%s   %s %d%s", form ? form->GetDisplayFullName() : "?", T("高潮次數", "climaxes"), ac.climaxes,
                    d.active() && d.climaxed(ac) ? T("（本組已完成）", " (done this set)") : "");
                ImGui::ProgressBar(std::clamp(ac.excitement / 100.0f, 0.0f, 1.0f));
            }
        }

        // ---------------------------------------------------------------- 動畫庫
        void tabLibrary()
        {
            auto& a = app();
            if (!a.catalogReady) {
                ImGui::Text("%s", T("正在讀取動畫清單…", "Loading scenes..."));
                return;
            }
            needScene();

            ImGui::SetNextItemWidth(260);
            ImGui::InputTextWithHint("##search", T("搜尋名稱、動作、標籤、動畫包", "Search name, action, tag, pack"), g_search.data(), g_search.size());
            ImGui::SameLine();
            const std::array<const char*, 6> cats{ T("全部類型", "All types"), T("一般", "Idle"), T("前戲", "Foreplay"), T("愛撫", "Stimulation"), T("主戲", "Intercourse"), T("高潮", "Climax") };
            ImGui::SetNextItemWidth(150);
            ImGui::Combo("##category", &g_category, cats.data(), static_cast<int>(cats.size()));
            ImGui::SameLine();
            ImGui::Checkbox(T("只顯示目前可用", "Usable now only"), &g_onlyUsable);
            updateFilter();

            if (ImGui::Button(T("< 上一個", "< Previous"))) stepPreview(-1);
            ImGui::SameLine();
            if (ImGui::Button(T("下一個 >", "Next >"))) stepPreview(1);
            ImGui::SameLine();
            if (ImGui::Button(T("隱藏滑鼠預覽", "Hands-free preview")) && g_window) g_window->BlockUserInput = false;
            tip(T("視窗留在畫面上但交還操控；用快速鍵切換動畫，再按一次編輯器快速鍵回到視窗", "Keeps the window but returns control to the game; press the editor key to come back"));
            ImGui::SameLine();
            ImGui::BeginDisabled(!a.threadRunning);
            if (ImGui::Button("-##speed")) a.changeSpeed(-1);
            ImGui::SameLine();
            if (ImGui::Button("+##speed")) a.changeSpeed(1);
            ImGui::EndDisabled();
            ImGui::SameLine();
            ImGui::Text("%s %d/%d", T("速度", "Speed"), a.last.speed, a.last.maxSpeed);

            auto* set = currentSet();
            if (set && !set->stages.empty()) {
                ImGui::Text("%s: %s / %s", T("「加入」的目標", "\"Add\" target"), set->name.c_str(), set->stages[g_stage].name.c_str());
            } else {
                ImGui::Text("%s", T("到「編排」分頁建立動作組後，就能從這裡加入動畫", "Create a set in the Compose tab to add scenes from here"));
            }
            ImGui::Text("%s: %d%s", T("符合", "Matches"), static_cast<int>(g_filtered.size()), g_filtered.size() > kMaxRows ? T("（只列出前 300 筆，請縮小搜尋）", " (first 300 shown; narrow the search)") : "");

            constexpr auto flags = ImGui::ImGuiTableFlags_RowBg | ImGui::ImGuiTableFlags_ScrollY | ImGui::ImGuiTableFlags_Resizable | ImGui::ImGuiTableFlags_BordersInnerH;
            if (!ImGui::BeginTable("##scenes", 4, flags)) return;
            ImGui::TableSetupScrollFreeze(0, 1);
            ImGui::TableSetupColumn("##do", ImGui::ImGuiTableColumnFlags_WidthFixed, 170);
            ImGui::TableSetupColumn(T("名稱", "Name"), ImGui::ImGuiTableColumnFlags_WidthStretch, 3);
            ImGui::TableSetupColumn(T("類型 / 動作", "Type / actions"), ImGui::ImGuiTableColumnFlags_WidthStretch, 3);
            ImGui::TableSetupColumn(T("動畫包", "Pack"), ImGui::ImGuiTableColumnFlags_WidthStretch, 1.5f);
            ImGui::TableHeadersRow();
            for (std::size_t i = 0; i < std::min(g_filtered.size(), kMaxRows); ++i) {
                const auto* s = a.catalog.find(g_filtered[i]);
                if (!s) continue;
                ImGui::PushID(static_cast<int>(i));
                ImGui::TableNextRow();
                ImGui::TableNextColumn();
                ImGui::BeginDisabled(!a.usable.contains(s->key));
                if (ImGui::SmallButton(T("預覽", "Preview"))) a.preview(s->id);
                ImGui::EndDisabled();
                ImGui::SameLine();
                ImGui::BeginDisabled(!set || set->stages.empty());
                if (ImGui::SmallButton(T("加入", "Add"))) {
                    auto& list = set->stages[g_stage].scenes;
                    if (std::find(list.begin(), list.end(), s->id) == list.end()) {
                        list.push_back(s->id);
                        a.dirty = true;
                    }
                }
                ImGui::EndDisabled();
                ImGui::TableNextColumn();
                const auto label = (a.previewing == s->id ? "> " : "") + sceneLabel(s->id);
                ImGui::TextUnformatted(label.c_str());
                if (ImGui::IsItemHovered()) {
                    const auto why = whyNot(*s);
                    ImGui::SetTooltip("%s%s%s", s->id.c_str(), why.empty() ? "" : "\n", why.c_str());
                }
                ImGui::TableNextColumn();
                std::string info = categoryName(s->category);
                for (const auto& x : s->actions) info += " " + x;
                ImGui::TextUnformatted(info.c_str());
                ImGui::TableNextColumn();
                ImGui::TextUnformatted(s->modpack.c_str());
                ImGui::PopID();
            }
            ImGui::EndTable();
        }

        // ---------------------------------------------------------------- 編排
        AnimationSet blankSet()
        {
            AnimationSet s;
            s.name = std::string(T("新動作組", "New set")) + " " + std::to_string(app().sets.size() + 1);
            s.stages.push_back({ .name = T("前戲", "Foreplay"), .threshold = 0, .speedTo = 0.5f });
            s.stages.push_back({ .name = T("主戲", "Main"), .threshold = 35, .speedFrom = 0.1f, .speedTo = 0.7f });
            s.stages.push_back({ .name = T("衝刺", "Finale"), .threshold = 70, .speedFrom = 0.6f });
            return s;
        }

        void stageEditor(AnimationSet& set, Stage& st, bool isLast)
        {
            auto& a = app();
            a.dirty |= inputText(T("階段名稱", "Stage name"), st.name);
            a.dirty |= ImGui::SliderFloat(T("進入門檻（興奮度）", "Start at excitement"), &st.threshold, 0, 99, "%.0f");
            if (st.scenes.size() > 1) a.dirty |= ImGui::SliderFloat(T("每個動畫秒數", "Seconds per scene"), &st.sceneSeconds, 5, 300, "%.0f");
            if (!isLast) a.dirty |= ImGui::SliderFloat(T("階段最長秒數", "Max stage seconds"), &st.maxSeconds, 5, 600, "%.0f");
            a.dirty |= ImGui::SliderFloat(T("起始速度", "Speed at start"), &st.speedFrom, 0, 1, "%.2f");
            a.dirty |= ImGui::SliderFloat(T("結束速度", "Speed at end"), &st.speedTo, 0, 1, "%.2f");
            a.dirty |= ImGui::Checkbox(T("隨機順序", "Shuffle"), &st.shuffle);

            ImGui::Separator();
            if (st.scenes.empty()) ImGui::TextWrapped("%s", T("尚無動畫。到「動畫庫」按「加入」。", "No scenes yet. Use Add in the Library tab."));
            std::optional<std::size_t> remove, up;
            for (std::size_t i = 0; i < st.scenes.size(); ++i) {
                ImGui::PushID(static_cast<int>(i));
                const bool ok = a.usable.contains(toLower(st.scenes[i]));
                ImGui::BeginDisabled(!ok);
                if (ImGui::SmallButton(T("預覽", "Preview"))) a.preview(st.scenes[i]);
                ImGui::EndDisabled();
                ImGui::SameLine();
                ImGui::BeginDisabled(i == 0);
                if (ImGui::SmallButton(T("上移", "Up"))) up = i;
                ImGui::EndDisabled();
                ImGui::SameLine();
                if (ImGui::SmallButton(T("移除", "Remove"))) remove = i;
                ImGui::SameLine();
                const auto label = sceneLabel(st.scenes[i]) + (a.threadRunning && !ok ? T("（目前不可用）", " (not usable now)") : "");
                ImGui::TextUnformatted(label.c_str());
                ImGui::PopID();
            }
            if (up) std::swap(st.scenes[*up], st.scenes[*up - 1]);
            if (remove) st.scenes.erase(st.scenes.begin() + static_cast<std::ptrdiff_t>(*remove));
            a.dirty |= up.has_value() || remove.has_value();

            if (isLast && !st.scenes.empty()) {
                std::vector<const Scene*> scenes;
                for (const auto& id : st.scenes) {
                    if (const auto s = a.catalog.find(id)) scenes.push_back(s);
                }
                if (!scenes.empty()) {
                    for (const auto pos : unsatisfied(scenes, scenes.front()->actors.size())) {
                        ImGui::TextWrapped(T("注意：最後階段沒有動畫能讓第 %d 位角色高潮，會等到超時才協助換組。", "Note: no scene in the last stage lets actor %d climax; it will wait for the timeout."), static_cast<int>(pos + 1));
                    }
                }
            }
            ImGui::Separator();
            ImGui::BeginDisabled(!a.threadRunning);
            if (ImGui::Button(T("從這個階段試播", "Play from this stage"))) a.play(set, g_stage);
            ImGui::EndDisabled();
        }

        void tabCompose()
        {
            auto& a = app();
            if (ImGui::Button(T("新增動作組", "New set"))) {
                a.sets.push_back(blankSet());
                g_set = a.sets.size() - 1;
                g_stage = 0;
                a.dirty = true;
            }
            ImGui::SameLine();
            ImGui::BeginDisabled(!a.threadRunning);
            if (ImGui::Button(T("依目前角色自動產生", "Generate for current actors"))) a.autoBuild();
            ImGui::EndDisabled();

            auto* set = currentSet();
            if (!set) {
                ImGui::TextWrapped("%s", T("還沒有動作組。沒有自訂組時，自動演出會自行編排。", "No sets yet. Without any, auto-play builds its own."));
                return;
            }
            ImGui::SameLine();
            if (ImGui::Button(T("複製", "Duplicate"))) {
                auto copy = *set;
                copy.name += " *";
                a.sets.push_back(std::move(copy));
                g_set = a.sets.size() - 1;
                a.dirty = true;
            }
            ImGui::SameLine();
            if (ImGui::Button(T("刪除", "Delete"))) ImGui::OpenPopup("##delete");
            if (ImGui::BeginPopup("##delete")) {
                ImGui::Text(T("刪除「%s」？", "Delete \"%s\"?"), a.sets[g_set].name.c_str());
                if (ImGui::Button(T("確定刪除", "Delete it"))) {
                    a.sets.erase(a.sets.begin() + static_cast<std::ptrdiff_t>(g_set));
                    a.dirty = true;
                    ImGui::CloseCurrentPopup();
                }
                ImGui::EndPopup();
            }
            set = currentSet();  // 上面的操作可能讓指標失效
            if (!set) return;

            ImGui::BeginChild("##sets", ImGui::ImVec2(240, 0), ImGui::ImGuiChildFlags_Border);
            for (std::size_t i = 0; i < a.sets.size(); ++i) {
                ImGui::PushID(static_cast<int>(i));
                a.dirty |= ImGui::Checkbox("##on", &a.sets[i].enabled);
                tip(T("勾選的組才會被自動演出選用", "Only checked sets are used by auto-play"));
                ImGui::SameLine();
                const auto label = a.sets[i].name + "##set";
                if (ImGui::Selectable(label.c_str(), i == g_set)) {
                    g_set = i;
                    g_stage = 0;
                }
                ImGui::PopID();
            }
            ImGui::EndChild();
            ImGui::SameLine();

            set = currentSet();
            ImGui::BeginChild("##editor", ImGui::ImVec2(0, 0), ImGui::ImGuiChildFlags_Border);
            a.dirty |= inputText(T("名稱", "Name"), set->name);
            for (std::size_t i = 0; i < set->stages.size(); ++i) {
                ImGui::PushID(static_cast<int>(i));
                if (i > 0) ImGui::SameLine();
                const auto label = std::to_string(i + 1) + ". " + set->stages[i].name + "##stage";
                if (ImGui::RadioButton(label.c_str(), i == g_stage)) g_stage = i;
                ImGui::PopID();
            }
            if (ImGui::Button(T("新增階段", "Add stage"))) {
                Stage st;
                st.name = std::string(T("階段", "Stage")) + " " + std::to_string(set->stages.size() + 1);
                st.threshold = set->stages.empty() ? 0.0f : std::min(99.0f, set->stages.back().threshold + 15.0f);
                set->stages.push_back(std::move(st));
                g_stage = set->stages.size() - 1;
                a.dirty = true;
            }
            if (!set->stages.empty()) {
                ImGui::SameLine();
                if (ImGui::Button(T("刪除此階段", "Delete stage"))) {
                    set->stages.erase(set->stages.begin() + static_cast<std::ptrdiff_t>(g_stage));
                    a.dirty = true;
                    currentSet();
                }
                ImGui::SameLine();
                if (ImGui::Button(T("依門檻排序", "Sort by threshold"))) {
                    sanitize(*set);
                    a.dirty = true;
                }
            }
            ImGui::Separator();
            if (!set->stages.empty()) stageEditor(*set, set->stages[g_stage], g_stage + 1 == set->stages.size());
            ImGui::EndChild();
        }

        // ---------------------------------------------------------------- 設定
        void keyRow(const char* label, std::uint32_t& key)
        {
            ImGui::PushID(label);
            const auto text = g_capture == &key ? std::string(T("請按新按鍵…", "Press a key...")) : std::string("0x") + std::format("{:02X}", key);
            if (ImGui::Button(text.c_str(), ImGui::ImVec2(160, 0))) g_capture = &key;
            ImGui::SameLine();
            ImGui::Text("%s", label);
            ImGui::PopID();
        }

        void tabSettings()
        {
            auto& a = app();
            auto& s = a.settings;
            bool  c = false;

            c |= ImGui::Checkbox(T("OStim 場景開始後自動接手", "Take over when an OStim scene starts"), &s.autoStart);
            c |= ImGui::SliderFloat(T("接手前等待秒數", "Delay before taking over"), &s.startDelay, 0, 60, "%.0f");
            c |= ImGui::Checkbox(T("不干預其他 MOD 控制的場景", "Leave scenes controlled by other mods alone"), &s.respectScripted);
            ImGui::Separator();

            const std::array<const char*, 3> metrics{ T("最高的角色", "Highest actor"), T("平均", "Average"), T("最低的角色", "Lowest actor") };
            int                              m = static_cast<int>(s.metric);
            if (ImGui::Combo(T("以誰的興奮度推進", "Advance by excitement of"), &m, metrics.data(), static_cast<int>(metrics.size()))) {
                s.metric = static_cast<Metric>(m);
                c = true;
            }
            c |= ImGui::SliderFloat(T("每階段最短秒數", "Min seconds per stage"), &s.minStageSeconds, 1, 120, "%.0f");
            c |= ImGui::SliderFloat(T("興奮度停滯幾秒就推進", "Advance after stalling for"), &s.plateauSeconds, 5, 180, "%.0f");
            c |= ImGui::Checkbox(T("最後階段前不高潮", "Hold climax until the last stage"), &s.holdClimax);
            c |= ImGui::Checkbox(T("依興奮度自動調整速度", "Control speed by excitement"), &s.controlSpeed);
            c |= ImGui::SliderFloat(T("偏離編排後幾秒拉回", "Return after leaving the set for"), &s.returnSeconds, 2, 60, "%.0f");
            ImGui::Separator();

            c |= ImGui::SliderFloat(T("全員高潮後停留秒數", "Seconds between climax and fade"), &s.afterglowSeconds, 0, 60, "%.0f");
            c |= ImGui::Checkbox(T("換組時興奮度歸零", "Reset excitement on a new set"), &s.resetExcitement);
            c |= ImGui::Checkbox(T("最後階段超時則協助高潮", "Trigger climax if the last stage times out"), &s.assistClimax);
            if (s.assistClimax) c |= ImGui::SliderFloat(T("最後階段超時秒數", "Last stage timeout"), &s.finalMaxSeconds, 15, 900, "%.0f");
            ImGui::Separator();

            c |= ImGui::Checkbox(T("隨機挑選動作組（不勾 = 依清單順序）", "Random set order"), &s.randomSets);
            c |= ImGui::Checkbox(T("沒有可用的自訂組時自動編排", "Build sets when no custom set fits"), &s.autoSets);
            c |= ImGui::Checkbox(T("自訂組與自動編排混用", "Mix generated sets with mine"), &s.mixAutoSets);
            if (ImGui::Checkbox(T("允許以道具擔任男性位置", "Allow strap-on roles"), &s.allowStrapOn)) {
                c = true;
                a.refreshUsable();
            }
            ImGui::Separator();

            ImGui::Text("%s", T("快速鍵（點一下再按新按鍵，Esc 取消）", "Hotkeys (click, then press a key; Esc cancels)"));
            keyRow(T("開關編輯器", "Open / close editor"), s.keyEditor);
            keyRow(T("開始 / 停止自動演出", "Start / stop auto-play"), s.keyToggle);
            keyRow(T("淡出並換下一組", "Fade to next set"), s.keyNextSet);
            keyRow(T("預覽上一個動畫", "Preview previous scene"), s.keyPrevScene);
            keyRow(T("預覽下一個動畫", "Preview next scene"), s.keyNextScene);
            a.dirty |= c;
        }

        // ---------------------------------------------------------------- 視窗
        void close()
        {
            g_capture = nullptr;
            if (g_window) {
                g_window->IsOpen = false;
                g_window->BlockUserInput = true;
            }
            app().editorSeen = {};
        }

        void __stdcall renderWindow()
        {
            std::scoped_lock l(app().mutex);
            auto&            a = app();
            a.editorSeen = std::chrono::steady_clock::now();
            // 框架開窗時會凍結遊戲；預覽需要動畫繼續跑
            if (const auto main = RE::Main::GetSingleton()) main->GetRuntimeData().freezeTime = false;

            const auto vp = ImGui::GetMainViewport();
            ImGui::SetNextWindowPos(ImGui::ImVec2(vp->Pos.x + 20, vp->Pos.y + 40), ImGui::ImGuiCond_FirstUseEver);
            ImGui::SetNextWindowSize(ImGui::ImVec2(vp->Size.x * 0.42f, vp->Size.y * 0.85f), ImGui::ImGuiCond_FirstUseEver);
            bool open = true;
            if (ImGui::Begin("OStim Auto Director##OAD", &open, ImGui::ImGuiWindowFlags_NoCollapse)) {
                // 此行固定為 ASCII，字型沒有中文時也能切換
                if (ImGui::RadioButton("ZH-TW", !a.settings.english)) a.settings.english = false, a.dirty = true;
                ImGui::SameLine();
                if (ImGui::RadioButton("English", a.settings.english)) a.settings.english = true, a.dirty = true;
                if (!a.message.empty()) ImGui::TextWrapped("%s", a.message.c_str());

                if (ImGui::BeginTabBar("##tabs")) {
                    if (ImGui::BeginTabItem(T("播放###play", "Play###play"))) {
                        tabPlay();
                        ImGui::EndTabItem();
                    }
                    if (ImGui::BeginTabItem(T("動畫庫###library", "Library###library"))) {
                        tabLibrary();
                        ImGui::EndTabItem();
                    }
                    if (ImGui::BeginTabItem(T("編排###compose", "Compose###compose"))) {
                        tabCompose();
                        ImGui::EndTabItem();
                    }
                    if (ImGui::BeginTabItem(T("設定###settings", "Settings###settings"))) {
                        tabSettings();
                        ImGui::EndTabItem();
                    }
                    ImGui::EndTabBar();
                }
            }
            ImGui::End();
            if (!open) close();
        }

        void __stdcall renderSection()
        {
            if (ImGui::Button("Open editor") && g_window) {
                g_window->BlockUserInput = true;
                g_window->IsOpen = true;
                if (const auto main = SKSEMenuFramework::GetMainWindow()) main->IsOpen = false;
            }
        }

        bool typingElsewhere()
        {
            const auto map = RE::ControlMap::GetSingleton();
            return map && map->GetRuntimeData().textEntryCount > 0;
        }

        bool __stdcall onInput(RE::InputEvent* event)
        {
            if (!event || event->device.get() != RE::INPUT_DEVICE::kKeyboard) return false;
            const auto button = event->AsButtonEvent();
            if (!button || !button->IsDown()) return false;
            const auto       key = button->GetIDCode();
            std::scoped_lock l(app().mutex);
            auto&            a = app();
            const auto&      s = a.settings;

            if (g_capture) {
                if (key != 0x01) {
                    *g_capture = key;
                    a.dirty = true;
                }
                g_capture = nullptr;
                return true;
            }
            if (typingElsewhere()) return false;

            if (key == s.keyEditor) {
                if (!g_window) return false;
                if (!g_window->IsOpen) {
                    g_window->BlockUserInput = true;
                    g_window->IsOpen = true;
                } else if (!g_window->BlockUserInput) {
                    g_window->BlockUserInput = true;  // 從隱藏滑鼠預覽回到視窗
                } else {
                    close();
                }
                return true;
            }
            if (!a.threadRunning) return false;
            if (key == s.keyToggle) {
                a.toggleDirector();
            } else if (key == s.keyNextSet) {
                a.nextSet();
            } else if (a.editorOpen() && key == s.keyPrevScene) {
                stepPreview(-1);
            } else if (a.editorOpen() && key == s.keyNextScene) {
                stepPreview(1);
            } else {
                return false;
            }
            return true;
        }
    }

    void install()
    {
        if (!GetMenuFrameworkModule()) {
            logger::warn("SKSE Menu Framework not loaded: auto-play still works, but there is no editor and no hotkeys");
            return;
        }
        if (const auto version = SKSEMenuFramework::GetMenuFrameworkVersion(); version < 3.0f) {
            logger::error("SKSE Menu Framework {} is too old; version 3 is required for the editor", version);
            return;
        }
        SKSEMenuFramework::SetSection("OStim Auto Director");
        SKSEMenuFramework::AddSectionItem("Editor", renderSection);
        g_window = SKSEMenuFramework::AddWindow(renderWindow, true);
        SKSEMenuFramework::AddInputEvent(onInput);
    }
}
