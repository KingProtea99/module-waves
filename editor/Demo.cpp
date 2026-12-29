// An arena with two gates and a tower: the waves ask for enemies, the demo makes them while its pool has room, the tower defeats them.
#include "waves/sim/Waves.h"
#include "waves/view/WavesView.h"

#include "mealkit/editor/ModuleDemo.h"

#include <cmath>
#include <cstring>

namespace {

using mealkit::f32;
using mealkit::u32;
using namespace waves;

// A .waves file as a designer writes it
constexpr const char* kFile = R"(@format waves 1

wave scouts
  wait 2
  group[0].enemy grunt
  group[0].count 6
  group[0].perPlayer 3
  group[0].every 0.6
  group[0].place west

wave pincer
  wait 4
  group[0].enemy grunt
  group[0].count 10
  group[0].perPlayer 4
  group[0].every 0.5
  group[0].place west
  group[1].enemy runner
  group[1].count 7
  group[1].perPlayer 3
  group[1].every 0.4
  group[1].delay 1.5
  group[1].place east

wave brute
  wait 4
  timeLimit 20
  group[0].enemy brute
  group[0].place east
  group[1].enemy grunt
  group[1].count 12
  group[1].perPlayer 5
  group[1].every 0.3
  group[1].place west
)";

struct Look {
    const char* name;
    f32 radius, speed; // pixels, pixels a tick
    int health;        // shots
    ImU32 color;
};
constexpr Look kLooks[] = {{"grunt", 7.0f, 1.6f, 1, IM_COL32(110, 160, 230, 255)},
                           {"runner", 5.5f, 3.4f, 1, IM_COL32(240, 178, 84, 255)},
                           {"brute", 15.0f, 0.8f, 6, IM_COL32(228, 92, 74, 255)}};
constexpr u32 kPool = 40;
constexpr f32 kHeight = 250.0f;

struct Enemy {
    bool alive = false;
    u32 look = 0;
    int health = 0;
    ImVec2 at;
};

} // namespace

MEALKIT_MODULE_DEMO(waves_demo, "waves", "Hold an arena against three waves that repeat and grow") {
    static mealkit::editor::ModuleDemo demo = mealkit::editor::ModuleDemo::atGameRate();
    static Book book;
    static Tuning tuning;
    static Waves w;
    static Enemy enemies[kPool];
    static int players = 1, maxAlive = 12, growth = 50, room = 30;
    static bool tower = true;
    static f32 width = 600.0f;
    static u32 made = 0, shotAt = 0;
    static ImVec2 shot;

    const auto tell = [&](const Changes& changes) {
        for (const Change& c : changes) {
            const char* name = book.names[c.wave].c_str();
            switch (c.what) {
            case What::Started: demo.event("%s: started, %u enemies", name, notSpawned(w) + w.askedCount); break;
            case What::Cleared: demo.event("%s: cleared", name); break;
            case What::TimeUp: demo.event("%s: time is up, the next wave comes with %u still alive", name, w.living); break;
            case What::AllCleared: demo.event("all waves cleared"); break;
            }
        }
    };
    const auto kill = [&](Enemy& e) {
        e.alive = false;
        defeated(w);
    };
    const auto hit = [&](Enemy& e) {
        if (--e.health <= 0) kill(e);
    };

    const u32 steps = demo.begin(window, "Says which enemies appear, how many, when and where. The game makes them and reports the defeated ones, so any kind of enemy works.");
    if (demo.restarted()) {
        std::vector<std::string> errors;
        load(book, {{"waves/arena.waves", kFile}}, errors);
        for (const std::string& e : errors) demo.event("%s", e.c_str());
        for (Enemy& e : enemies) e = {};
        w = {};
        made = shotAt = 0;
        start(w, book, demo.tick());
    }
    tuning.repeatFrom = 2;
    tuning.growth = static_cast<u32>(growth);
    tuning.maxAlive = static_cast<u32>(maxAlive);
    setPlayers(w, static_cast<u32>(players));

    const ImVec2 middle(width * 0.5f, kHeight * 0.56f);
    for (u32 i = 0; i < steps; ++i) {
        const u32 tick = demo.nextTick();
        tell(step(w, book, tuning, tick));
        for (const Spawn& s : spawns(w, book)) {
            Enemy* place = nullptr;
            for (u32 n = 0; n < static_cast<u32>(room) && !place; ++n)
                if (!enemies[n].alive) place = &enemies[n];
            if (!place) {
                putBack(w, book, s.id, tick);
                demo.event("no room for a %s: asked for again in a second", s.enemy);
                continue;
            }
            u32 look = 0;
            while (look < 2 && std::strcmp(kLooks[look].name, s.enemy) != 0) ++look;
            const f32 across = static_cast<f32>(++made * 37u % 100u) * 0.01f; // spread over the gate
            place->alive = true;
            place->look = look;
            place->health = kLooks[look].health;
            place->at = ImVec2(std::strcmp(s.place, "east") == 0 ? width - 12.0f : 12.0f, middle.y + (across - 0.5f) * 90.0f);
        }
        Enemy* nearest = nullptr;
        f32 best = 0.0f;
        for (Enemy& e : enemies) {
            if (!e.alive) continue;
            const f32 x = middle.x - e.at.x, y = middle.y - e.at.y, distance = std::sqrt(x * x + y * y);
            if (distance > 42.0f) { // walk to the tower, a little around it
                const Look& look = kLooks[e.look];
                e.at.x += (x / distance + y / distance * 0.35f) * look.speed;
                e.at.y += (y / distance - x / distance * 0.35f) * look.speed;
            }
            if (!nearest || distance < best) nearest = &e, best = distance;
        }
        if (tower && nearest && tick % 18 == 0) {
            shot = nearest->at;
            shotAt = tick;
            hit(*nearest);
        }
    }

    demo.beginMain();
    const auto c = demo.canvas("##arena", 0.0f, kHeight);
    width = c.size.x;
    const ImU32 text = ImGui::GetColorU32(ImGuiCol_Text), dim = ImGui::GetColorU32(ImGuiCol_TextDisabled);
    for (const bool east : {false, true}) {
        const f32 x = east ? width - 6.0f : 0.0f;
        c.draw->AddRectFilled(c(x, middle.y - 55.0f), c(x + 6.0f, middle.y + 55.0f), demo.solid());
        c.draw->AddText(c(east ? width - 42.0f : 12.0f, middle.y - 74.0f), dim, east ? "east" : "west");
    }
    c.draw->AddCircle(c(middle.x, middle.y), 34.0f, dim);
    c.draw->AddCircleFilled(c(middle.x, middle.y), 12.0f, demo.solid());
    if (shotAt && demo.tick() - shotAt < 4) c.draw->AddLine(c(middle.x, middle.y), c(shot.x, shot.y), text, 2.0f);
    for (Enemy& e : enemies) {
        if (!e.alive) continue;
        const Look& look = kLooks[e.look];
        c.draw->AddCircleFilled(c(e.at.x, e.at.y), look.radius, look.color);
        const f32 x = c.mouse.x - e.at.x, y = c.mouse.y - e.at.y, reach = look.radius + 6.0f;
        if (c.clicked && x * x + y * y < reach * reach) kill(e);
    }
    WavesVm vm; // what the HUD shows
    fill(vm, w, book, tuning, demo.tick());
    char words[96];
    const auto line = [&](f32 y, ImU32 color) {
        const ImVec2 size = ImGui::CalcTextSize(words);
        c.draw->AddText(c((width - size.x) * 0.5f, y), color, words);
    };
    if (!vm.open) std::snprintf(words, sizeof(words), "stopped");
    else std::snprintf(words, sizeof(words), "Wave %u: %s", vm.number, w.wave < book.count() ? book.names[w.wave].c_str() : "");
    line(8.0f, text);
    if (vm.waiting) std::snprintf(words, sizeof(words), "starts in %u", vm.seconds);
    else if (vm.timed) std::snprintf(words, sizeof(words), "next wave in %u", vm.seconds);
    else words[0] = 0;
    line(26.0f, IM_COL32(255, 210, 122, 255));
    demo.endCanvas(c);
    std::snprintf(words, sizeof(words), "enemies left: %u, alive: %u", vm.left, w.living);
    demo.bar(vm.leftRatio, words);
    demo.section("Groups of this wave");
    for (u32 g = 0; g < 2; ++g) { // the waves above have at most two
        const Group& group = book.waves[w.wave].group[g];
        const u32 total = w.phase == Phase::Fighting ? w.squads[g].total : sizeOf(group, w.players, w.round, tuning.growth);
        if (total) std::snprintf(words, sizeof(words), "%s from the %s  %u / %u", group.enemy.c_str(), group.place.c_str(), w.squads[g].spawned, total);
        else std::snprintf(words, sizeof(words), "-");
        demo.bar(total ? static_cast<f32>(w.squads[g].spawned) / static_cast<f32>(total) : 0.0f, words);
    }
    demo.endMain();

    demo.beginSide();
    demo.section("Do something");
    if (demo.button("Skip the wait", -FLT_MIN) && !skip(w, demo.tick())) demo.event("skip: no wait to end");
    if (demo.button("Defeat everyone", -FLT_MIN))
        for (Enemy& e : enemies)
            if (e.alive) kill(e);
    if (demo.button("Report one more defeat", -FLT_MIN)) demo.event(defeated(w) ? "counted: one enemy fewer to wait for" : "ignored: nobody is alive");
    if (w.phase == Phase::Idle) {
        if (demo.button("Start", -FLT_MIN)) start(w, book, demo.tick());
    } else if (demo.button("Stop", -FLT_MIN)) {
        stop(w);
        for (Enemy& e : enemies) e = {};
        demo.event("stopped");
    }
    mkkit::checkbox("The tower shoots", &tower);
    demo.section("Settings (used at once)");
    ImGui::PushItemWidth(-FLT_MIN);
    ImGui::SliderInt("##players", &players, 1, 4, "players: %d (from the next wave)");
    ImGui::SliderInt("##alive", &maxAlive, 0, 40, "at most %d alive (0: any)");
    ImGui::SliderInt("##growth", &growth, 0, 200, "%d %% more each round");
    ImGui::SliderInt("##room", &room, 1, static_cast<int>(kPool), "the game has room for %d");
    ImGui::PopItemWidth();
    demo.endSide();

    demo.lookFor({{"Let two players play from the next wave on", "The wave being fought keeps its size: players count when a wave starts."},
                  {"Allow only 5 alive", "The groups wait for room and take turns, so no group keeps another out."},
                  {"Give the game room for 3", "It puts back what it can't make. The wave asks again and still ends."},
                  {"Turn the tower off in the third wave", "Its time limit runs out: the next wave comes, and the living ones stay to be defeated."}});
    demo.events();
    demo.code("for (const waves::Change& c : waves::step(state.waves, book, tuning.waves, tick)) onWave(c);\n"
              "for (const waves::Spawn& s : waves::spawns(state.waves, book))\n"
              "    if (!makeEnemy(s.enemy, s.place)) waves::putBack(state.waves, book, s.id, tick); // the Pool is full\n"
              "\n"
              "waves::defeated(state.waves);                                      // where an enemy dies");
}
