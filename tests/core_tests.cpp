// 核心邏輯測試：用模擬的 OStim 執行緒 + 真實的 OStim 場景檔驗證
#include "core/AutoBuilder.h"
#include "core/Catalog.h"
#include "core/Director.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <fstream>

using namespace oad;
static int fails = 0;
#define CHECK(c) do { if (!(c)) { ++fails; std::printf("FAIL %s:%d  %s\n", __func__, __LINE__, #c); } } while (0)

struct FakeOStim
{
    Snapshot                         snap;
    const Catalog*                   cat = nullptr;
    std::set<std::string>            broken;       // 切不過去的場景
    std::vector<Command>             log;
    std::vector<std::pair<std::string, float>> pending;
    bool                             hold = false;
    float                            rate = 2.0f;
    std::string                      climaxScene;  // 高潮時自動跳去的場景
    bool                             earlyClimax = false;
    std::set<std::string>            finalScenes;

    FakeOStim(int n = 2)
    {
        snap.valid = true;
        snap.scene = "start";
        snap.maxSpeed = 3;
        for (int i = 0; i < n; ++i) snap.actors.push_back({ .id = 0x14u + i, .female = i > 0, .schlong = i == 0 });
    }
    void run(const Command& c)
    {
        log.push_back(c);
        using T = Command::Type;
        switch (c.type) {
        case T::Navigate: case T::CutTo: pending = { { c.scene, 0.5f } }; break;
        case T::FadeTo: pending = { { c.scene, 1.0f } }; break;
        case T::SetSpeed: snap.speed = c.speed; CHECK(c.speed >= 0 && c.speed <= snap.maxSpeed); break;
        case T::HoldClimax: hold = true; break;
        case T::ReleaseClimax: hold = false; break;
        case T::TriggerClimax: for (auto& a : snap.actors) if (a.id == c.actor) climax(a); break;
        case T::ResetExcitement: for (auto& a : snap.actors) if (a.id == c.actor) a.excitement = 0; break;
        }
    }
    void climax(ActorInfo& a)
    {
        ++a.climaxes;
        a.excitement = a.female ? 10.0f : -3.0f;
        if (!finalScenes.empty() && !finalScenes.contains(snap.scene)) earlyClimax = true;
        if (!climaxScene.empty()) pending = { { climaxScene, 0.25f } };
    }
    void step(float dt)
    {
        for (auto& p : pending) if ((p.second -= dt) <= 0 && !broken.contains(p.first)) snap.scene = p.first;
        std::erase_if(pending, [](auto& p) { return p.second <= 0; });
        const Scene* s = cat ? cat->find(snap.scene) : nullptr;
        for (std::size_t i = 0; i < snap.actors.size(); ++i) {
            auto& a = snap.actors[i];
            const float st = s ? s->actors[i].stimulation : 1.0f;
            const float mx = s ? s->actors[i].maxStimulation : 100.0f;
            if (a.excitement < mx) a.excitement = std::min(mx, a.excitement + st * rate * dt);
            if (a.excitement >= 100 && !hold) climax(a);
        }
    }
};

static void simulate(Director& d, FakeOStim& o, float seconds, const std::function<bool()>& until = {})
{
    for (float t = 0; t < seconds; t += 0.25f) {
        for (auto& c : d.takeCommands()) o.run(c);
        o.step(0.25f);
        d.tick(o.snap, 0.25f);
        if (until && until()) break;
    }
    for (auto& c : d.takeCommands()) o.run(c);
}
static AnimationSet demo(const std::string& p)
{
    AnimationSet s;
    s.name = p;
    s.stages = { { .name = "1", .threshold = 0, .scenes = { p + "a" } }, { .name = "2", .threshold = 30, .scenes = { p + "b1", p + "b2" } }, { .name = "3", .threshold = 70, .scenes = { p + "c" } } };
    return s;
}
static int count(const FakeOStim& o, Command::Type t) { return (int)std::count_if(o.log.begin(), o.log.end(), [t](auto& c) { return c.type == t; }); }

static void progressesAndLoops()
{
    Director d(1); FakeOStim o; int n = 0;
    o.finalScenes = { "Ac", "Bc" };
    d.nextSet = [&] { return demo(n++ % 2 ? "B" : "A"); };
    d.start(o.snap);
    std::vector<std::size_t> stages;
    simulate(d, o, 400, [&] { if (d.round() == 1 && (stages.empty() || stages.back() != d.stage())) stages.push_back(d.stage()); return d.round() >= 4; });
    CHECK((stages == std::vector<std::size_t>{ 0, 1, 2 }));
    CHECK(d.round() == 4);
    CHECK(count(o, Command::Type::FadeTo) == 3);      // 每次換組都用淡出
    CHECK(!o.earlyClimax);                            // 高潮只發生在最後階段
    for (auto& a : o.snap.actors) CHECK(a.climaxes >= 3);
    d.stop(); for (auto& c : d.takeCommands()) o.run(c);
    CHECK(!o.hold && !d.active());                    // 停止後不會留下高潮鎖
}
static void waitsForBoth()
{
    Director d(1); FakeOStim o;
    d.settings.assistClimax = false; d.settings.holdClimax = false;
    d.nextSet = [] { return demo("A"); };
    d.start(o.snap);
    simulate(d, o, 20);
    o.snap.actors[0].climaxes = 1;
    simulate(d, o, 5);
    CHECK(d.round() == 1 && d.phase() != Director::Phase::Afterglow);
    o.snap.actors[1].climaxes = 1;
    simulate(d, o, 1);
    CHECK(d.phase() == Director::Phase::Afterglow);
    simulate(d, o, 8);
    CHECK(d.round() == 2);
}
static void plateauAndAssist()
{
    Director d(1); FakeOStim o; o.rate = 0;           // 興奮度永遠不動
    d.nextSet = [] { return demo("A"); };
    d.start(o.snap);
    simulate(d, o, 80);
    CHECK(d.stage() == 2);                            // 停滯也會推進
    simulate(d, o, 200, [&] { return d.round() == 2; });
    CHECK(d.round() == 2);                            // 超時協助後仍會換組
}
static void brokenScenes()
{
    Director d(1); FakeOStim o; o.broken = { "Aa", "Ab1" };
    d.nextSet = [] { return demo("A"); };
    d.start(o.snap);
    simulate(d, o, 60);
    CHECK(d.failedScenes().contains("Aa"));
    CHECK(d.active() && d.stage() >= 1);
    Director e(1); FakeOStim p; p.broken = { "Aa", "Ab1", "Ab2", "Ac" };
    e.nextSet = [] { return demo("A"); };
    e.start(p.snap);
    simulate(e, p, 400);
    CHECK(!e.active() && !p.hold);                    // 全部失敗：乾淨停下，不無限重試
}
static void returnsAfterClimaxScene()
{
    Director d(1); FakeOStim o; o.climaxScene = "AutoClimax";
    d.nextSet = [] { return demo("A"); };
    d.start(o.snap);
    o.snap.actors[1].excitement = -40;                // 兩人錯開
    simulate(d, o, 300, [&] { return d.round() == 3; });
    CHECK(d.round() == 3);
}
static void endsWithThread()
{
    Director d(1); FakeOStim o;
    d.nextSet = [] { return demo("A"); };
    d.start(o.snap);
    simulate(d, o, 10);
    o.snap.valid = false;
    d.tick(o.snap, 0.25f);
    CHECK(!d.active() && d.takeCommands().empty());   // 場景被結束：不再送任何指令
}
static void skipSet()
{
    Director d(1); FakeOStim o;
    d.nextSet = [] { return demo("A"); };
    d.start(o.snap); simulate(d, o, 5); d.requestNextSet(); simulate(d, o, 1);
    CHECK(d.round() == 2 && count(o, Command::Type::FadeTo) == 1);
}
static void persistence()
{
    const auto dir = std::filesystem::temp_directory_path() / "oad_test";
    std::filesystem::remove_all(dir);
    std::vector<AnimationSet> sets{ demo("中文") }, back;
    CHECK(saveSets(dir / "sets.json", sets) && loadSets(dir / "sets.json", back));
    CHECK(back.size() == 1 && back[0].name == "中文" && back[0].stages.size() == 3 && back[0].stages[1].scenes.size() == 2);
    Settings s, t; s.metric = Metric::Lowest; s.afterglowSeconds = 9; s.keyEditor = 7;
    CHECK(saveSettings(dir / "s.json", s) && loadSettings(dir / "s.json", t));
    CHECK(t.metric == Metric::Lowest && t.afterglowSeconds == 9 && t.keyEditor == 7);
    std::ofstream(dir / "bad.json") << "{ nope";
    CHECK(!loadSets(dir / "bad.json", back) && back.size() == 1);
    std::ofstream(dir / "odd.json") << R"({"sets":[1,{"name":5,"stages":[{"threshold":"x","scenes":[1,"ok"]}]}]})";
    CHECK(loadSets(dir / "odd.json", back) && back[0].stages[0].scenes.size() == 1);
}
static ActorInfo human(std::uint32_t id, bool female, bool schlong)
{
    ActorInfo a{ .id = id, .female = female, .schlong = schlong, .requirements = { "anus", "foot", "hand", "mouth", "nipple", "penis" } };
    if (female) a.requirements.insert({ "vagina", "breast" });
    if (schlong) a.requirements.insert("testicles");
    return a;
}
static void creatures()
{
    // 動畫包自訂的類型與條件必須以 OStim 的角色資料判斷，不可因為不認得就排除
    Scene s; s.id = "x";
    s.actors = { { .type = "npc", .requirements = { "vagina" } }, { .type = "draugr", .requirements = { "packcustom", "penis" } } };
    ActorInfo draugr{ .id = 2, .type = "draugr", .requirements = { "packcustom", "penis" } };
    CHECK(fits(s, { human(1, true, false), draugr }, { .intendedSexOnly = true }));
    CHECK(fits(s, { human(1, true, true), draugr }, {}));   // 玩家有 schlong 時也不影響生物
    draugr.requirements.erase("packcustom");
    CHECK(mismatch(s, { human(1, true, false), draugr }, {}).detail == "packcustom");
    CHECK(mismatch(s, { human(1, true, false), human(2, false, true) }, {}).kind == Mismatch::Kind::Type);

    std::mt19937 rng(1);
    s.category = Category::Intercourse; s.noRandom = true;
    CHECK(buildSet({ &s }, rng, true).has_value());
}
static void realData(const char* root)
{
    Catalog c; c.load(root);
    std::printf("scenes=%zu broken=%zu\n", c.scenes().size(), c.brokenFiles());
    CHECK(c.scenes().size() > 200 && c.brokenFiles() == 0);
    const std::vector<ActorInfo> mf{ human(1, false, true), human(2, true, false) }, ff{ human(1, true, false), human(2, true, false) },
        mm{ human(1, false, true), human(2, false, true) }, f{ human(1, true, false) }, m{ human(1, false, true) };
    std::mt19937 rng(3);
    for (auto& [name, who] : std::vector<std::pair<const char*, std::vector<ActorInfo>>>{ { "MF", mf }, { "FF", ff }, { "MM", mm }, { "F", f }, { "M", m } }) {
        std::map<std::string, std::vector<const Scene*>> by;
        for (auto& s : c.scenes()) if (fits(s, who, { .intendedSexOnly = true })) by[s.furniture].push_back(&s);
        for (auto& [furn, v] : by) {
            int k[5]{}; for (auto* s : v) ++k[(int)s->category];
            auto set = buildSet(v, rng, true);
            std::printf("%s %-16s n=%-3zu idle=%d fore=%d stim=%d sex=%d cum=%d set=", name, furn.c_str(), v.size(), k[0], k[1], k[2], k[3], k[4]);
            if (!set) { std::puts("-"); continue; }
            for (auto& st : set->stages) { std::printf(" [%s", st.name.c_str()); for (auto& id : st.scenes) { std::printf(" %s", id.c_str()); CHECK(c.find(id)); } std::printf("]"); }
            std::puts("");
            // 以真實刺激值跑三輪
            Director d(5); FakeOStim o(0); o.cat = &c; o.snap.actors = who; o.snap.scene = v.front()->id;
            d.nextSet = [&] { return buildSet(v, rng, true); };
            d.start(o.snap);
            simulate(d, o, 1800, [&] { return d.round() == 4; });
            CHECK(d.round() == 4);
        }
    }
}
int main(int argc, char** argv)
{
    progressesAndLoops(); waitsForBoth(); plateauAndAssist(); brokenScenes(); returnsAfterClimaxScene(); endsWithThread(); skipSet(); persistence(); creatures();
    if (argc > 1) realData(argv[1]);
    std::printf(fails ? "%d FAILED\n" : "ALL OK\n", fails);
    return fails != 0;
}
