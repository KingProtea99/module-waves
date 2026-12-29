// Waves module tests: files and their problems, exact ticks, how waves end, repeating, players, room on the map, what the game can't make,
// hostile amounts, hashing and snapshots, the registered system with flow rows, the HUD's values, the examples of docs/index.md.
#include "waves/sim/Waves.h"
#include "waves/sim/WavesSystem.h"
#include "waves/view/WavesView.h"

#include "mealkit/core/Composition.h"
#include "mealkit/core/Hash.h"
#include "mealkit/core/Random.h"
#include "mealkit/data/Tables.h"
#include "mealkit/platform/Paths.h"

#include <cmath>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <initializer_list>
#include <iterator>
#include <limits>
#include <string>
#include <type_traits>
#include <vector>

static int g_failed = 0;
#define CHECK(x)                                                                                                       \
    do {                                                                                                               \
        if (!(x)) {                                                                                                    \
            std::printf("%s(%d): FAIL %s\n", __FILE__, __LINE__, #x);                                                  \
            ++g_failed;                                                                                                \
        }                                                                                                              \
    } while (0)

using namespace waves;
using mealkit::f32;
namespace sys = mealkit::systems;
using mealkit::reflect::hashOf;

static_assert(std::is_trivially_copyable_v<Waves> && !mealkit::reflect::hasStringField<Waves>());

static constexpr u32 kRate = 30;
static const f32 kNaN = std::numeric_limits<f32>::quiet_NaN();
static const f32 kInf = std::numeric_limits<f32>::infinity();

static bool mentions(const std::vector<std::string>& errors, const char* text) {
    for (const std::string& e : errors)
        if (e.find(text) != std::string::npos) return true;
    for (const std::string& e : errors) std::printf("  got: %s\n", e.c_str());
    return false;
}

static std::vector<sys::SourceFile> one(const std::string& text) { return {{"waves/a.waves", text}}; }

static Book bookOf(const std::string& waves) {
    Book book;
    std::vector<std::string> errors;
    CHECK(load(book, one("@format waves 1\n" + waves), errors));
    for (const std::string& e : errors) std::printf("%s\n", e.c_str());
    return book;
}

// A match with only waves in it: remembers what each tick brought
struct Rig {
    Book book;
    Tuning tuning;
    Waves w;
    u32 tick = 0;

    explicit Rig(const std::string& text) : book(bookOf(text)) {}
    Changes next() { return step(w, book, tuning, ++tick); }
    void to(u32 last) { // steps up to and including this tick
        while (tick < last) next();
    }
};

static bool is(const Changes& c, std::initializer_list<What> whats) {
    if (c.count != whats.size()) return false;
    u32 i = 0;
    for (const What what : whats)
        if (c.change[i++].what != what) return false;
    return true;
}

static void loading() {
    Book book;
    std::vector<std::string> errors;
    // What a wave says when it says nothing else
    CHECK(load(book, one("@format waves 1\nwave a\n  group[0].enemy grunt\n"), errors) && errors.empty() && book.count() == 1);
    const Wave& a = book.waves[0];
    CHECK(book.names[0] == "a" && a.wait.value == 5 * kRate && a.ends == Ends::Defeated && a.timeLimit.value == 0);
    CHECK(a.group[0].enemy == "grunt" && a.group[0].count == 1 && a.group[0].perPlayer == 0 && a.group[0].every.value == kRate && a.group[0].delay.value == 0 && a.group[0].place.empty());

    // File after file, each from top to bottom
    CHECK(load(book, {{"waves/1.waves", "@format waves 1\nwave z\n  ends Spawned\n  group[3].enemy x\nwave y\n  group[0].enemy x\n"}, {"waves/2.waves", "@format waves 1\nwave b\n  group[0].enemy x\n"}}, errors));
    CHECK(book.count() == 3 && book.names[0] == "z" && book.names[1] == "y" && book.names[2] == "b" && book.waves[0].ends == Ends::Spawned);

    // Nothing to read is no mistake: there are no waves
    CHECK(load(book, {}, errors) && book.count() == 0 && load(book, one(""), errors) && load(book, one("@format waves 1\n# later\n"), errors) && errors.empty());

    // Every mistake with its file and line, and no waves rather than half of them
    CHECK(!load(book, one("@format waves 1\nwave ok\n  group[0].enemy grunt\n\nwave none\n  wait 3\nwave two words\n  group[0].enemy grunt\n"
                          "wave typo\n  group[0].enmy grunt\nwave zero\n  group[1].enemy grunt\n  group[1].count 0\n"
                          "wave many\n  group[0].enemy grunt\n  group[0].count 10001\nwave minus\n  group[0].enemy grunt\n  group[0].count -1\n"
                          "wave half\n  group[0].enemy grunt\n  group[0].count 1.5\nwave lost\n  group[0].enemy grunt\n  group[2].count 4\n"
                          "wave ends\n  ends Never\n  group[0].enemy grunt\nwave seven\n  ends 7\n  group[0].enemy grunt\n"),
                  errors));
    CHECK(book.count() == 0 && book.waves.empty() && book.names.empty());
    CHECK(mentions(errors, "waves/a.waves(5): wave none: it has no enemies: write group[0].enemy"));
    CHECK(mentions(errors, "waves/a.waves(7): wave two: a wave's name is one word"));
    CHECK(mentions(errors, "waves/a.waves(9): wave typo: unknown field 'group[0].enmy'; did you mean 'group[0].enemy'?"));
    CHECK(mentions(errors, "waves/a.waves(11): wave zero: group[1]: its count is 0"));
    CHECK(mentions(errors, "waves/a.waves(14): wave many: group[0]: count and perPlayer are at most 10000"));
    CHECK(mentions(errors, "waves/a.waves(17): wave minus: group[0]: count and perPlayer are at most 10000"));
    CHECK(mentions(errors, "waves/a.waves(20): wave half: bad value '1.5' for field 'group[0].count'"));
    CHECK(mentions(errors, "waves/a.waves(23): wave lost: group[2] has no enemy"));
    CHECK(mentions(errors, "waves/a.waves(26): wave ends: bad value 'Never' for field 'ends'"));
    CHECK(mentions(errors, "waves/a.waves(29): wave seven: ends is Defeated or Spawned"));
    CHECK(errors.size() == 11); // typo: the unknown field, and no enemy because of it

    // What a copied line leaves behind: a second enemy for the same group, or settings of a group that has none
    errors.clear();
    CHECK(!load(book, one("@format waves 1\nwave a\n  group[0].enemy grunt\n  group[0].enemy runner\nwave b\n  wait 1\n  group[0].enemy grunt\n  wait 2\n"), errors) && errors.size() == 2);
    CHECK(mentions(errors, "waves/a.waves(2): wave a: group[0].enemy is written twice") && mentions(errors, "waves/a.waves(5): wave b: wait is written twice"));
    for (const char* line : {"count 2", "perPlayer 2", "every 3", "delay 3", "place west"}) {
        errors.clear();
        CHECK(!load(book, one(std::string("@format waves 1\nwave a\n  group[0].enemy grunt\n  group[1].") + line + "\n"), errors) && errors.size() == 1);
        CHECK(mentions(errors, "waves/a.waves(2): wave a: group[1] has no enemy"));
    }

    // Times a number can't hold, or that make no sense
    for (const char* time : {"-1", "nan", "inf", "1e30", "86401"}) {
        errors.clear();
        CHECK(!load(book, one(std::string("@format waves 1\nwave a\n  wait ") + time + "\n  group[0].enemy x\n"), errors) && errors.size() == 1);
        CHECK(mentions(errors, "waves/a.waves(2): wave a: wait is from 0 to 86400 seconds"));
    }
    errors.clear();
    CHECK(!load(book, one("@format waves 1\nwave a\n  timeLimit -1\n  group[0].enemy x\n  group[0].every -1\n  group[0].delay -1\n"), errors) && errors.size() == 3);
    CHECK(mentions(errors, "group[0].every is from 0") && mentions(errors, "group[0].delay is from 0") && mentions(errors, "timeLimit is from 0"));
    errors.clear();
    CHECK(load(book, one("@format waves 1\nwave a\n  wait 86400\n  group[0].enemy x\n"), errors) && book.waves[0].wait.value == 86400 * kRate);

    // The same name twice: in one file (the reader says it), in two files
    errors.clear();
    CHECK(!load(book, one("@format waves 1\nwave a\n  group[0].enemy x\nwave a\n  group[0].enemy x\n"), errors) && mentions(errors, "waves/a.waves(4)"));
    errors.clear();
    CHECK(!load(book, {{"waves/1.waves", "@format waves 1\nwave a\n  group[0].enemy x\n"}, {"waves/2.waves", "@format waves 1\n\nwave a\n  group[0].enemy x\n"}}, errors));
    CHECK(errors.size() == 1 && mentions(errors, "waves/2.waves(3): wave a: another file has a wave of this name too"));

    // As many as fit, and one more
    std::string many = "@format waves 1\n";
    for (u32 i = 0; i < kMaxWaves; ++i) many += "wave w" + std::to_string(i) + "\n  group[0].enemy x\n";
    errors.clear();
    CHECK(load(book, one(many), errors) && book.count() == 64);
    CHECK(!load(book, one(many + "wave last\n  group[0].enemy x\n"), errors) && errors.size() == 1 && mentions(errors, "waves: 65 waves, at most 64"));

    // The numbering follows names, not numbers
    const std::string base = "wave a\n  wait 1\n  group[0].enemy x\nwave b\n  group[0].enemy y\n";
    const u32 numbering = bookOf(base).numbering;
    CHECK(numbering == bookOf("wave a\n  wait 9\n  group[0].enemy x\n  group[0].count 7\nwave b\n  group[0].enemy y\n").numbering);
    CHECK(numbering != bookOf("wave a\n  group[0].enemy x\nwave c\n  group[0].enemy y\n").numbering);
    CHECK(numbering != bookOf("wave a\n  group[0].enemy x\nwave b\n  group[0].enemy x\n").numbering);
    CHECK(numbering != bookOf("wave a\n  group[0].enemy x\n").numbering);
}

static void timing() {
    Rig r("wave a\n  wait 2\n  group[0].enemy grunt\n  group[0].count 3\n  group[0].every 0.5\n  group[0].place west\n  group[1].enemy runner\n  group[1].delay 1\n"
          "wave b\n  wait 0\n  group[0].enemy brute\n");
    CHECK(!r.next() && r.w.phase == Phase::Idle); // nothing before start
    r.tick = 100;
    CHECK(start(r.w, r.book, r.tick) && r.w.phase == Phase::Waiting && r.w.number == 1 && untilNext(r.w, r.book, r.tuning, 100) == 60);
    CHECK(!start(r.w, r.book, r.tick)); // running already
    for (u32 t = 101; t < 160; ++t) CHECK(!r.next() && r.w.askedCount == 0);
    CHECK(untilNext(r.w, r.book, r.tuning, 159) == 1);

    // The tick the wait is over: the wave starts and its first enemy comes. Then one every 15 ticks, the runner after 30
    std::vector<std::pair<u32, std::string>> came;
    for (u32 t = 160; t < 220; ++t) {
        const Changes c = r.next();
        CHECK(t == 160 ? is(c, {What::Started}) && c.change[0].wave == 0 : !c);
        for (const Spawn& s : spawns(r.w, r.book)) came.push_back({t, std::string(s.enemy) + "@" + s.place});
    }
    const std::vector<std::pair<u32, std::string>> wanted = {{160, "grunt@west"}, {175, "grunt@west"}, {190, "runner@"}, {190, "grunt@west"}};
    CHECK(came == wanted);
    CHECK(r.w.living == 4 && enemiesLeft(r.w) == 4 && notSpawned(r.w) == 0 && untilNext(r.w, r.book, r.tuning, r.tick) == 0);

    // Three of four: goes on. The last: cleared in the next step, and the next wave (no wait) one tick later
    CHECK(defeated(r.w, 3) == 3 && !r.next() && defeated(r.w) == 1);
    Changes c = r.next();
    CHECK(is(c, {What::Cleared}) && c.change[0].wave == 0 && r.w.phase == Phase::Waiting && r.w.wave == 1 && r.w.number == 2 && r.w.askedCount == 0);
    c = r.next();
    CHECK(is(c, {What::Started}) && c.change[0].wave == 1 && r.w.askedCount == 1 && std::strcmp(spawns(r.w, r.book).spawn[0].enemy, "brute") == 0);
    CHECK(defeated(r.w) == 1);
    c = r.next();
    CHECK(is(c, {What::Cleared, What::AllCleared}) && c.change[1].wave == 1 && r.w.phase == Phase::Done);
    CHECK(!r.next() && r.w.phase == Phase::Done && r.w.number == 2 && defeated(r.w) == 0);
    CHECK(start(r.w, r.book, r.tick, 1) && r.w.wave == 1 && r.w.number == 2); // again, from the second
}

static void endings() {
    // Spawned: the next wait runs while they still fight. The last wave waits for all, also for those of earlier waves
    Rig r("wave a\n  wait 0\n  ends Spawned\n  group[0].enemy x\n  group[0].count 2\nwave b\n  wait 1\n  ends Spawned\n  timeLimit 2\n  group[0].enemy x\n");
    start(r.w, r.book, 0);
    r.to(1 + kRate);
    CHECK(r.w.phase == Phase::Fighting && r.w.living == 2);
    CHECK(is(r.next(), {What::Cleared}) && r.w.phase == Phase::Waiting && r.w.living == 2);
    CHECK(enemiesLeft(r.w) == 2);
    r.to(r.tick + kRate);
    CHECK(r.w.phase == Phase::Fighting && r.w.wave == 1 && r.w.living == 3);
    r.to(r.tick + 10 * kRate); // neither its ends nor its time limit ends the last wave
    CHECK(r.w.phase == Phase::Fighting && untilNext(r.w, r.book, r.tuning, r.tick) == 0);
    defeated(r.w, 2);
    CHECK(!r.next());
    defeated(r.w, 1);
    CHECK(is(r.next(), {What::Cleared, What::AllCleared}));

    // The time limit: exactly its tick, what had not come by then stays away, who is alive stays
    Rig t("wave a\n  wait 0\n  timeLimit 2\n  group[0].enemy x\n  group[0].count 10\nwave b\n  wait 3\n  group[0].enemy y\n");
    start(t.w, t.book, 0);
    t.to(60);
    CHECK(t.w.phase == Phase::Fighting && t.w.living == 2 && untilNext(t.w, t.book, t.tuning, 60) == 1);
    const Changes c = t.next();
    CHECK(is(c, {What::TimeUp}) && c.change[0].wave == 0 && t.w.phase == Phase::Waiting && t.w.living == 2 && notSpawned(t.w) == 0 && t.w.askedCount == 0);
    t.to(61 + 90);
    CHECK(t.w.phase == Phase::Fighting && t.w.wave == 1 && t.w.living == 3);

    // Defeated in the tick the limit runs out: cleared, not timed out
    Rig both("wave a\n  wait 0\n  timeLimit 1\n  group[0].enemy x\nwave b\n  group[0].enemy x\n");
    start(both.w, both.book, 0);
    both.to(kRate);
    defeated(both.w);
    CHECK(is(both.next(), {What::Cleared}));

    // A wave without enemies ends at once, and never more than one wave in a tick, also when it repeats for ever without a wait
    Rig none("wave a\n  wait 0\n  group[0].enemy x\n  group[0].count 0\n  group[0].perPlayer 2\n");
    start(none.w, none.book, 0);
    CHECK(is(none.next(), {What::Started, What::Cleared, What::AllCleared}) && none.w.phase == Phase::Done);
    none.tuning.repeatFrom = 1;
    start(none.w, none.book, none.tick);
    for (u32 i = 1; i < 10; ++i) {
        CHECK(is(none.next(), {What::Started, What::Cleared}));
        CHECK(none.w.round == i && none.w.number == i + 1);
    }
    setPlayers(none.w, 2);
    CHECK(is(none.next(), {What::Started}) && none.w.living == 1);

    // Skip ends a wait, once, and nothing else
    Rig s("wave a\n  wait 60\n  group[0].enemy x\n");
    CHECK(!skip(s.w, 0));
    start(s.w, s.book, 0);
    s.to(5);
    CHECK(skip(s.w, 5) && !skip(s.w, 5) && is(s.next(), {What::Started}) && !skip(s.w, 6));

    // Stop forgets everything but the players
    setPlayers(s.w, 3);
    CHECK(stop(s.w) && !stop(s.w) && s.w.phase == Phase::Idle && s.w.living == 0 && s.w.number == 0 && s.w.players == 3 && !s.next());
    CHECK(!start(s.w, s.book, 6, 1) && !start(s.w, s.book, 6, kNone) && start(s.w, s.book, 6));
    Waves empty;
    CHECK(!start(empty, Book{}, 0) && !step(empty, Book{}, Tuning{}, 1));
    // Handed another book in the middle: ends instead of reading past it
    CHECK(!step(s.w, Book{}, s.tuning, 7) && s.w.phase == Phase::Idle);
}

static void repeating() {
    Rig r("wave a\n  wait 0\n  group[0].enemy x\n  group[0].every 0\nwave b\n  wait 0\n  group[0].enemy x\n  group[0].count 10\n  group[0].every 0\nwave c\n  wait 0\n  group[0].enemy x\n  group[0].count 3\n  group[0].every 0\n");
    r.tuning.repeatFrom = 2;
    r.tuning.growth = 50;
    start(r.w, r.book, 0);
    std::vector<u32> sizes, waves, numbers;
    for (u32 i = 0; i < 7; ++i) {
        r.next();
        sizes.push_back(r.w.living);
        waves.push_back(r.w.wave);
        numbers.push_back(r.w.number);
        defeated(r.w, kNone);
        r.next();
    }
    CHECK((sizes == std::vector<u32>{1, 10, 3, 15, 4, 20, 6})); // 3 * 1.5 rounded down
    CHECK((waves == std::vector<u32>{0, 1, 2, 1, 2, 1, 2}));
    CHECK((numbers == std::vector<u32>{1, 2, 3, 4, 5, 6, 7}));

    CHECK(nextWave(r.book, r.tuning, 2) == 1);
    r.tuning.repeatFrom = 0;
    CHECK(nextWave(r.book, r.tuning, 2) == kNone && nextWave(r.book, r.tuning, 0) == 1);
    r.tuning.repeatFrom = 99; // past the end: the last one again
    CHECK(nextWave(r.book, r.tuning, 2) == 2 && nextWave(Book{}, r.tuning, 0) == kNone);

    // Sizes stay in range whatever they are made of
    Group g;
    g.enemy = "x";
    g.count = 4;
    g.perPlayer = 3;
    CHECK(sizeOf(g, 1, 0, 20) == 4 && sizeOf(g, 0, 0, 20) == 4 && sizeOf(g, 3, 0, 20) == 10 && sizeOf(g, 3, 2, 20) == 14 && sizeOf(g, 1000, 0, 0) == 4 + 3 * 63);
    CHECK(sizeOf(g, 1, kNone, kNone) == kMost && sizeOf(g, 1, 1u << 31, 1u << 31) == kMost); // the second would come out as 4 in 64 bits
    g.count = g.perPlayer = kNone;
    CHECK(sizeOf(g, kNone, kNone, kNone) == kMost && sizeOf(g, 1, 0, 0) == kMost);
    g.count = g.perPlayer = 0;
    CHECK(sizeOf(g, kNone, kNone, kNone) == 0);
    g = {};
    CHECK(sizeOf(g, 1, 0, 0) == 0); // no enemy, no size

    // Counters at their end stay there
    r.tuning.repeatFrom = 3;
    start(r.w, r.book, r.tick, 2);
    r.w.round = r.w.number = kNone;
    r.next();
    CHECK(r.w.living == kMaxSpawns && r.w.squads[0].total == kMost);
    r.w.squads[0].spawned = kMost;
    defeated(r.w, kNone);
    CHECK(is(r.next(), {What::Cleared}) && r.w.round == kNone && r.w.number == kNone);
}

static void players() {
    Rig r("wave a\n  wait 0\n  group[0].enemy x\n  group[0].count 2\n  group[0].perPlayer 3\n  group[0].every 0\nwave b\n  wait 0\n  group[0].enemy x\n  group[0].perPlayer 1\n  group[0].every 0\n");
    CHECK(!setPlayers(r.w, 1) && !setPlayers(r.w, 0) && setPlayers(r.w, 2) && !setPlayers(r.w, 2) && setPlayers(r.w, kNone) && r.w.players == kMaxPlayers);
    setPlayers(r.w, 3);
    start(r.w, r.book, 0);
    CHECK(r.w.players == 3);
    r.next();
    CHECK(r.w.living == 8);
    setPlayers(r.w, 1); // two leave: this wave keeps its size, the next one is smaller
    r.next();
    CHECK(r.w.living == 8 && r.w.squads[0].total == 8);
    defeated(r.w, 8);
    r.next();
    r.next();
    CHECK(r.w.wave == 1 && r.w.living == 1);
}

static void room() {
    // The limit holds, and one gone lets one in. The groups take turns: the big one doesn't keep the boss out
    Rig r("wave a\n  wait 0\n  group[0].enemy x\n  group[0].count 100\n  group[0].every 0\n  group[1].enemy boss\n  group[1].every 0\n  group[2].enemy y\n  group[2].count 100\n  group[2].every 0\n");
    r.tuning.maxAlive = 4;
    start(r.w, r.book, 0);
    r.next();
    std::string order;
    for (const Spawn& s : spawns(r.w, r.book)) order += s.enemy + std::string(" ");
    CHECK(order == "x boss y x " && r.w.living == 4);
    for (u32 i = 0; i < 20; ++i) CHECK(!r.next() && r.w.askedCount == 0 && r.w.living == 4);
    defeated(r.w, 2);
    r.next();
    CHECK(r.w.askedCount == 2 && r.w.living == 4 && r.w.squads[0].spawned == 3 && r.w.squads[2].spawned == 2);
    r.tuning.maxAlive = 2; // lowered while they live: nobody goes, nobody comes
    r.next();
    CHECK(r.w.living == 4 && r.w.askedCount == 0);

    // A burst comes in parts, and all of it comes
    Rig b("wave a\n  wait 0\n  group[0].enemy x\n  group[0].count 70\n  group[0].every 0\n");
    start(b.w, b.book, 0);
    b.next();
    CHECK(b.w.askedCount == 32 && spawns(b.w, b.book).count == 32);
    b.next();
    b.next();
    CHECK(b.w.askedCount == 6 && b.w.living == 70 && enemiesLeft(b.w) == 70);
    b.next();
    CHECK(b.w.askedCount == 0);

    // Held up, a group goes on at its own pace: no burst to catch up
    Rig h("wave a\n  wait 0\n  group[0].enemy x\n  group[0].count 5\n  group[0].every 1\n");
    h.tuning.maxAlive = 1;
    start(h.w, h.book, 0);
    h.to(100);
    CHECK(h.w.living == 1);
    h.tuning.maxAlive = 0;
    h.next();
    CHECK(h.w.living == 2);
    h.to(101 + kRate - 1);
    CHECK(h.w.living == 2);
    h.next();
    CHECK(h.w.living == 3);
}

static void noRoomInTheGame() {
    Rig r("wave a\n  wait 0\n  group[0].enemy x\n  group[0].count 2\n  group[0].every 0\n  group[1].enemy y\n  group[1].every 3\n  group[1].place gate\n");
    start(r.w, r.book, 0);
    r.next();
    const Spawns asked = spawns(r.w, r.book); // x y x
    CHECK(asked.count == 3 && std::strcmp(asked.spawn[1].enemy, "y") == 0);
    CHECK(putBack(r.w, r.book, asked.spawn[1].id, r.tick) && r.w.living == 2 && r.w.askedCount == 2 && notSpawned(r.w) == 1 && enemiesLeft(r.w) == 3);
    CHECK(!putBack(r.w, r.book, asked.spawn[1].id, r.tick) && !putBack(r.w, r.book, kNone, r.tick)); // once for each
    CHECK(putBack(r.w, r.book, asked.spawn[0].id, r.tick) && r.w.living == 1 && spawns(r.w, r.book).count == 1);

    // Everyone else is gone: the wave still waits for the two, x after a second, y after its own three
    CHECK(defeated(r.w) == 1);
    r.to(r.tick + kRate - 1);
    CHECK(r.w.phase == Phase::Fighting && r.w.living == 0);
    r.next();
    CHECK(r.w.askedCount == 1 && std::strcmp(spawns(r.w, r.book).spawn[0].enemy, "x") == 0);
    r.next();
    CHECK(!putBack(r.w, r.book, asked.spawn[0].id, r.tick)); // only for the last step
    r.to(1 + 3 * kRate - 1);
    CHECK(r.w.living == 1);
    r.next();
    CHECK(r.w.living == 2 && std::strcmp(spawns(r.w, r.book).spawn[0].place, "gate") == 0);
    // Given up: counts as gone, and the wave ends
    CHECK(defeated(r.w, 2) == 2 && !putBack(r.w, r.book, spawns(r.w, r.book).spawn[0].id, r.tick));
    CHECK(is(r.next(), {What::Cleared, What::AllCleared}));

    // A pool of 3 for a wave of 20: all of them come in the end
    Rig p("wave a\n  wait 0\n  group[0].enemy x\n  group[0].count 20\n  group[0].every 0.1\n");
    start(p.w, p.book, 0);
    u32 alive = 0, made = 0, most = 0;
    while (p.tick < 100 * kRate && p.w.phase != Phase::Done) {
        p.next();
        for (const Spawn& s : spawns(p.w, p.book)) {
            if (alive == 3) {
                CHECK(putBack(p.w, p.book, s.id, p.tick));
                continue;
            }
            ++alive;
            ++made;
        }
        CHECK(p.w.living == alive);
        most = alive > most ? alive : most;
        if (alive && p.tick % 20 == 0) {
            --alive;
            defeated(p.w);
        }
    }
    CHECK(p.w.phase == Phase::Done && made == 20 && most == 3);
}

// A game that does anything at any time. The count of living enemies must be the game's own, always
static u64 play(u64 seed, Waves* half = nullptr, const Waves* from = nullptr) {
    Rig r("wave a\n  wait 0.2\n  ends Spawned\n  group[0].enemy x\n  group[0].count 5\n  group[0].perPlayer 2\n  group[0].every 0.1\nwave b\n  wait 0.5\n  timeLimit 3\n  group[0].enemy x\n  group[0].count 40\n  group[0].every 0\n"
          "  group[1].enemy y\n  group[1].count 0\n  group[1].perPlayer 1\nwave c\n  wait 0\n  group[2].enemy z\n  group[2].delay 0.3\n");
    r.tuning.repeatFrom = 1;
    r.tuning.growth = 30;
    r.tuning.maxAlive = 25;
    mealkit::Pcg32 random(seed);
    start(r.w, r.book, 0);
    u32 alive = 0;
    for (u32 i = 0; i < 6000; ++i) {
        if (i == 3000 && half) *half = r.w;
        if (i == 3000 && from) r.w = *from; // the copy goes on as the original did
        r.next();
        for (const Spawn& s : spawns(r.w, r.book)) {
            if (random.next() % 5 == 0) {
                CHECK(putBack(r.w, r.book, s.id, r.tick));
            } else {
                ++alive;
            }
        }
        const u32 what = random.next() % 200;
        if (what < 40) {
            const u32 want = random.next() % 6, got = defeated(r.w, want);
            CHECK(got == (want < alive ? want : alive));
            alive -= got;
        } else if (what < 50) {
            setPlayers(r.w, random.next() % 9);
        } else if (what < 55) {
            skip(r.w, r.tick);
        } else if (what == 60 && stop(r.w)) {
            alive = 0;
        } else if (what > 190 && start(r.w, r.book, r.tick, random.next() % 4)) {
            alive = 0;
        }
        CHECK(r.w.living == alive && r.w.living <= 25);
        for (const Squad& s : r.w.squads) CHECK(s.spawned <= s.total && s.total <= kMost);
        if (g_failed) break;
    }
    CHECK(r.w.number > 0 || r.w.phase == Phase::Idle);
    return hashOf(r.w);
}

static void sameEverywhere() {
    Waves half;
    const u64 a = play(11, &half);
    CHECK(play(11) == a && play(12) != a);
    CHECK(play(11, nullptr, &half) == a); // a snapshot in the middle changes nothing
    Waves x, y;
    CHECK(hashOf(x) == hashOf(y));
    y.living = 1;
    CHECK(hashOf(x) != hashOf(y));
}

// ---------------------------------------------------------------- The registered system

// Stand-ins for the systems the flow rows of docs/index.md name: "say" reports an event by its number, "count" counts
namespace standin {
MEALKIT_STRUCT(Said) { MEALKIT_FIELD(u32, count, 0, "Count"); };
static bool say(sys::Context& c, Said&, u32 slot, u32, f32 amount) {
    c.emit(static_cast<u32>(amount), slot);
    return true;
}
static bool count(sys::Context& c, Said& s, u32, u32, f32) {
    if (!c.name || std::strcmp(c.name, "defend_the_camp") != 0) return false;
    ++s.count;
    return true;
}
} // namespace standin

MEALKIT_SYSTEM(standinMatch, "matchflow") {
    system.component<standin::Said>();
    system.events = {"countdownStart", "roundStart", "roundEnd", "matchEnd"};
    system.actions = {"say"};
    system.onAct<standin::Said, &standin::say>();
}
MEALKIT_SYSTEM(standinHealth, "health") {
    system.component<standin::Said>();
    system.events = {"damaged", "died"};
    system.actions = {"say"};
    system.onAct<standin::Said, &standin::say>();
}
MEALKIT_SYSTEM(standinTrigger, "objects.trigger") {
    system.component<standin::Said>();
    system.events = {"enter"};
    system.actions = {"say"};
    system.onAct<standin::Said, &standin::say>();
}
MEALKIT_SYSTEM(standinQuest, "quest") {
    system.component<standin::Said>();
    system.actions = {"count"};
    system.named = {"count"};
    system.onAct<standin::Said, &standin::count>();
}

// A project folder of its own for one test
struct Project {
    std::filesystem::path dir = std::filesystem::temp_directory_path() / "mealkit_waves_tests";
    std::string before = mealkit::projectRoot();

    Project() {
        std::filesystem::remove_all(dir);
        std::filesystem::create_directories(dir / "assets/waves");
        mealkit::setProjectRoot(dir.string());
    }
    ~Project() {
        mealkit::setProjectRoot(before);
        std::filesystem::remove_all(dir);
    }
    Project(const Project&) = delete;
    Project& operator=(const Project&) = delete;
    void write(const char* name, const std::string& text) const { std::ofstream(dir / "assets/waves" / name, std::ios::binary) << text; }
};

MEALKIT_STRUCT(WorldState) { MEALKIT_FIELD(sys::ComponentStore, parts, {}, "Parts"); };

struct Game {
    sys::Composition composition;
    sys::Runner runner;
    WorldState state;
    sys::ComponentStore& parts = state.parts;
    mealkit::sim::Table<sys::FlowRow> flow;
    std::vector<std::string> errors;
    u32 tick = 0;

    bool setup(const std::string& compose, const std::vector<const char*>& kinds = {}) {
        return sys::parseComposition("@format compose 1\n" + compose, "game.compose", composition, errors) && runner.setup(composition, kinds, parts, errors) &&
               runner.setFlow(flow, errors);
    }
    const Waves& w() const { return *wavesOf(parts); }
    const Book& book() const { return *runner.fileData<Book>("waves"); }
    bool act(const char* action, f32 amount = 1.0f, const char* name = nullptr) { return runner.actMatch(parts, "waves", action, amount, tick, name); }
    void next() {
        runner.clearEvents();
        runner.step(parts, ++tick);
    }
    std::string events() const { // "spawn:grunt started:a"
        std::string out;
        for (const sys::Runner::Fired& f : runner.events()) {
            if (std::strcmp(f.system->name, "waves") != 0) continue;
            CHECK(f.event.value == 1.0f && f.event.other == sys::kNoObject && f.event.slot == 0);
            out += (out.empty() ? "" : " ") + std::string(f.system->events[f.event.event]) + ":" + (f.event.name ? f.event.name : "");
        }
        return out;
    }
};

static void composed() {
    const Project project;
    project.write("1.waves", "@format waves 1\nwave first\n  wait 1\n  group[0].enemy grunt\n  group[0].count 2\n  group[0].every 0\n  group[0].place west\n");
    project.write("2.waves", "@format waves 1\nwave second\n  wait 0\n  timeLimit 1\n  group[0].enemy brute\n  group[1].enemy grunt\n  group[1].every 0\nwave third\n  wait 0\n  group[0].enemy brute\n");
    const char* compose = "kind Match\n  use waves\n    maxAlive 10\norder\n  waves\n  flow\n";
    Game g;
    CHECK(g.setup(compose));
    for (const std::string& e : g.errors) std::printf("%s\n", e.c_str());
    CHECK(g.runner.matchSettings<Tuning>("waves")->maxAlive == 10 && g.book().count() == 3);
    CHECK(g.w().phase == Phase::Waiting); // starts by itself
    while (g.tick < kRate - 1) {
        g.next();
        CHECK(g.events().empty());
    }
    g.next();
    CHECK(g.events() == "started:first spawn:grunt spawn:grunt");
    // The names are the file data's own, so they are good for as long as the match runs
    CHECK(g.runner.events()[1].event.name == g.book().waves[0].group[0].enemy.c_str() && g.runner.events()[0].event.name == g.book().names[0].c_str());
    const Spawns asked = spawns(*editWaves(g.parts), g.book());
    CHECK(asked.count == 2 && std::strcmp(asked.spawn[0].place, "west") == 0);

    // Amounts nobody meant
    const u64 untouched = hashOf(g.w());
    for (const f32 bad : {0.0f, -1.0f, -1e30f, 0.99f, kNaN, -kInf})
        for (const char* action : {"start", "defeated", "players"}) CHECK(!g.act(action, bad));
    for (const f32 bad : {0.0f, -1.0f, kNaN}) CHECK(!g.act("putBack", bad, "grunt"));
    CHECK(!g.act("putBack", 1, nullptr) && !g.act("putBack", 1, "brute") && !g.act("putBack", 1, "") && !g.act("skip") && !g.act("start"));
    CHECK(hashOf(g.w()) == untouched);

    CHECK(g.act("putBack", 1, "grunt") && g.w().living == 1);
    CHECK(g.act("defeated", 1.9f) && g.w().living == 0 && !g.act("defeated", 1e30f));
    for (u32 i = 0; i < kRate; ++i) g.next();
    CHECK(g.events() == "spawn:grunt" && g.w().living == 1);
    CHECK(g.act("defeated", kInf) && g.w().living == 0);
    CHECK(g.act("players", 3.7f) && g.w().players == 3 && g.act("players", kInf) && g.w().players == kMaxPlayers);
    g.next();
    CHECK(g.events() == "cleared:first");
    g.next();
    CHECK(g.events() == "started:second spawn:brute spawn:grunt");
    CHECK(g.act("putBack", 1e9f, "grunt") && !g.act("putBack", 1, "grunt") && g.w().living == 1);
    CHECK(g.act("defeated") && !g.act("putBack", 1, "brute") && g.w().squads[0].spawned == 1); // given up already: nothing to put back
    g.runner.clearEvents();
    editWaves(g.parts)->living = 1; // the brute is there after all, for what follows
    for (u32 i = 0; i < kRate; ++i) g.next();
    CHECK(g.events() == "timeUp:second" && g.w().living == 1);
    g.next();
    CHECK(g.act("defeated", 2));
    g.next();
    CHECK(g.events() == "cleared:third allCleared:third" && g.w().phase == Phase::Done);
    CHECK(!g.act("start", 4) && !g.act("start", 1e9f) && g.act("start", 3.5f) && g.w().wave == 2 && g.act("stop") && !g.act("stop") && g.w().phase == Phase::Idle);

    // Not by itself, when it says so
    Game quiet;
    CHECK(quiet.setup("kind Match\n  use waves\n    autoStart false\norder\n  waves\n  flow\n") && quiet.w().phase == Phase::Idle);
    quiet.next();
    CHECK(quiet.w().phase == Phase::Idle && quiet.act("start") && quiet.act("skip"));
    quiet.next();
    CHECK(quiet.events() == "started:first spawn:grunt spawn:grunt");

    // Two peers with the same calls have the same state
    Game a, b;
    CHECK(a.setup(compose) && b.setup(compose));
    for (u32 i = 0; i < 200; ++i) {
        for (Game* peer : {&a, &b}) {
            peer->next();
            if (i % 7 == 0) peer->act("defeated");
        }
        CHECK(hashOf(a.state) == hashOf(b.state));
    }
    CHECK(a.w().number == 3);
    b.act("players", 2);
    CHECK(hashOf(a.state) != hashOf(b.state));

    // Someone who joins late gets a's snapshot, and goes on like a
    mealkit::reflect::ByteWriter out;
    mealkit::reflect::saveStruct(mealkit::reflect::typeOf<WorldState>(), &a.state, out);
    Game late;
    CHECK(late.setup(compose));
    mealkit::reflect::ByteReader in(out.data().data(), out.data().size());
    CHECK(mealkit::reflect::loadStruct(mealkit::reflect::typeOf<WorldState>(), &late.state, in));
    late.tick = a.tick;
    for (Game* peer : {&a, &late}) peer->act("start");
    for (u32 i = 0; i < 100; ++i) {
        a.next();
        late.next();
        CHECK(a.events() == late.events() && hashOf(a.state) == hashOf(late.state));
    }

    // Only for the match, and the names are checked
    Game wrong;
    CHECK(!wrong.setup("kind Pawn\n  use waves\norder\n  waves\n", {"Pawn"}) && mentions(wrong.errors, "match system"));
    Game named;
    named.flow.ids = {"r"};
    named.flow.rows.resize(1);
    named.flow.rows[0].when = "waves.spawn";
    named.flow.rows[0].run = "waves.putBack";
    named.flow.rows[0].with = "goblin";
    CHECK(!named.setup(compose) && mentions(named.errors, "'waves.putBack' has no 'goblin'"));
    named.flow.rows[0].with = "brute";
    CHECK(named.setup(compose));

    // A broken file: the match says which line, and has no waves
    project.write("2.waves", "@format waves 1\nwave second\n  group[0].count 3\n");
    Game broken;
    CHECK(!broken.setup(compose) && mentions(broken.errors, "waves/2.waves(2): wave second: "));
}

static void editedWhileRunning() {
    const Project project;
    const std::string head = "@format waves 1\nwave a\n  wait 0\n  group[0].enemy x\n", tail = "wave c\n  wait 0\n  group[0].enemy x\n";
    project.write("a.waves", head + "wave b\n  wait 0\n  group[0].enemy x\n  group[0].count 3\n" + tail);
    const std::string compose = "kind Match\n  use waves\n    repeatFrom 1\norder\n  waves\n  flow\n";
    Game g;
    CHECK(g.setup(compose));
    const auto reload = [&] { return g.runner.reload(g.composition, g.flow, g.parts, g.tick, g.errors); };
    while (g.w().number < 5) { // wave b in the second round
        g.next();
        g.act("defeated", 9);
    }
    g.next();
    CHECK(g.w().phase == Phase::Fighting && g.w().wave == 1 && g.w().round == 1 && g.w().living == 1);

    // Numbers: the wave goes on as it is
    project.write("a.waves", head + "wave b\n  wait 0\n  group[0].enemy x\n  group[0].count 7\n" + tail);
    CHECK(reload());
    g.next();
    CHECK(g.w().phase == Phase::Fighting && g.w().squads[0].total == 3 && g.w().living == 1);

    // Another enemy: this wave begins again, in its round, and who is on the map still counts
    project.write("a.waves", head + "wave b\n  wait 0\n  group[0].enemy x\n  group[0].count 7\n  group[1].enemy y\n" + tail);
    CHECK(reload());
    g.next();
    CHECK(g.events() == "started:b spawn:x spawn:y" && g.w().number == 5 && g.w().round == 1 && g.w().living == 3 && g.w().squads[0].total == 7);

    // Its wave is gone: the last there is. A mistake changes nothing. No file at all: no waves, and they start when one appears
    project.write("a.waves", head);
    CHECK(reload());
    CHECK(g.act("players", 2)); // an action comes first: it doesn't work on the old numbers either
    CHECK(g.w().wave == 0 && g.w().phase == Phase::Waiting && g.w().living == 3);
    project.write("a.waves", head + "wave b\n");
    CHECK(!reload() && g.book().count() == 1);
    std::filesystem::remove(project.dir / "assets/waves/a.waves");
    CHECK(reload());
    g.next();
    CHECK(g.w().phase == Phase::Idle && g.book().count() == 0 && !g.act("start"));
    project.write("a.waves", head);
    CHECK(reload());
    g.next();
    CHECK(g.events() == "started:a spawn:x");

    // Stopped, or all cleared: an edit doesn't begin them again, the start action does
    CHECK(g.act("stop"));
    project.write("a.waves", head + tail);
    CHECK(reload());
    g.next();
    CHECK(g.events().empty() && g.w().phase == Phase::Idle && g.book().count() == 2);
    Game once;
    CHECK(once.setup("kind Match\n  use waves\norder\n  waves\n  flow\n"));
    while (once.w().phase != Phase::Done && once.tick < 100) {
        once.next();
        once.act("defeated", 9);
    }
    project.write("a.waves", head);
    CHECK(once.runner.reload(once.composition, once.flow, once.parts, once.tick, once.errors));
    once.next();
    CHECK(once.events().empty() && once.w().phase == Phase::Done && once.w().number == 2);
    CHECK(once.act("start") && once.w().phase == Phase::Waiting && once.w().number == 1);
}

// The code block of docs/index.md that starts with this line
static std::string example(const std::string& docs, const std::string& first) {
    const size_t at = docs.find("```\n" + first + "\n");
    CHECK(at != std::string::npos);
    if (at == std::string::npos) return {};
    const size_t from = docs.find('\n', at) + 1;
    return docs.substr(from, docs.find("\n```", from) + 1 - from);
}

static void documented(const std::string& moduleFolder) {
    std::ifstream in(moduleFolder + "/docs/index.md", std::ios::binary);
    std::string docs{std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
    std::erase(docs, '\r');
    const Project project;
    project.write("arena.waves", example(docs, "@format waves 1"));
    project.write("flow.table", "@format table 1\n" + example(docs, "row round_begins"));

    mealkit::data::TableText read;
    std::string warnings;
    CHECK(mealkit::data::readTableText((project.dir / "assets/waves/flow.table").string(), read, &warnings));
    Game g;
    g.flow.ids = read.ids;
    g.flow.rows.resize(read.ids.size());
    for (size_t i = 0; i < read.ids.size(); ++i) mealkit::reflect::fromText(mealkit::reflect::typeOf<sys::FlowRow>(), &g.flow.rows[i], read.rows[i], &warnings);
    CHECK(warnings.empty() && read.ids.size() == 5);
    CHECK(g.setup("kind Match\n  use matchflow\n  use quest\n  use waves\n    autoStart false\nkind Enemy\n  use health\nkind Pawn\n  use health\nkind Plate\n  use objects.trigger\n"
                  "order\n  matchflow\n  quest\n  health\n  objects.trigger\n  waves\n  flow\n",
                  {"Enemy", "Pawn", "Plate"}));
    for (const std::string& e : g.errors) std::printf("%s\n", e.c_str());
    if (!wavesOf(g.parts)) return;
    CHECK(g.book().count() == 3 && g.book().names[2] == "boss" && g.book().waves[1].group[1].delay.value == 4 * kRate);
    for (u32 slot = 0; slot < 40; ++slot) {
        g.runner.place(g.parts, "Enemy", slot, 0);
        g.runner.tag("Enemy", slot, "enemy");
    }
    g.runner.place(g.parts, "Pawn", 0, 0);
    g.runner.place(g.parts, "Plate", 0, 0);
    g.runner.tag("Plate", 0, "ready_plate");
    struct Id {
        u32 slot, generation;
    };
    // One tick in which something else reports an event
    const auto happens = [&](const char* kind, u32 slot, const char* system, u32 event) {
        g.runner.clearEvents();
        CHECK(g.runner.act(g.parts, kind, Id{slot, 1}, system, "say", static_cast<f32>(event), g.tick + 1));
        g.runner.step(g.parts, ++g.tick);
    };
    const u32 roundStart = 1, roundEnd = 2, died = 1, enter = 0;
    happens(sys::kMatchKind, 0, "matchflow", roundStart);
    CHECK(g.w().phase == Phase::Waiting && g.w().number == 1);
    happens("Plate", 0, "objects.trigger", enter);
    g.next();
    CHECK(g.w().phase == Phase::Fighting && g.w().living == 1);
    happens("Pawn", 0, "health", died); // a player: not an enemy fewer
    CHECK(g.w().living == 1);
    happens("Enemy", 7, "health", died);
    CHECK(g.w().living == 0);

    // The game defeats who it makes, one a tick, up to the boss and past it
    const auto quest = [&] { return g.parts.find<standin::Said>(sys::kMatchKind, 0, "quest")->count; };
    while (g.w().phase != Phase::Done && g.tick < 200 * kRate) {
        CHECK(quest() == 0);
        if (g.w().living) happens("Enemy", 0, "health", died);
        else g.next();
    }
    CHECK(g.w().phase == Phase::Done && quest() == 1);
    happens(sys::kMatchKind, 0, "matchflow", roundEnd);
    CHECK(g.w().phase == Phase::Idle);
}

static void hud(const std::string& moduleFolder) {
    Rig r("wave a\n  wait 2\n  timeLimit 10\n  group[0].enemy x\n  group[0].count 4\n  group[0].every 0\nwave b\n  wait 1\n  group[0].enemy x\n");
    WavesVm vm;
    const auto show = [&] { fill(vm, r.w, r.book, r.tuning, r.tick); };
    show();
    CHECK(!vm.open && !vm.done && !vm.waiting && !vm.timed && !vm.enemies && vm.left == 0 && vm.leftRatio == 0.0f && vm.seconds == 0);
    start(r.w, r.book, 0);
    show();
    CHECK(vm.open && vm.number == 1 && vm.waiting && !vm.timed && vm.seconds == 2 && !vm.enemies);
    r.to(1);
    show();
    CHECK(vm.seconds == 2); // 1.97 s: rounded up
    r.to(59);
    show();
    CHECK(vm.seconds == 1);
    r.to(60);
    show();
    CHECK(!vm.waiting && vm.timed && vm.seconds == 10 && vm.enemies && vm.left == 4 && vm.leftRatio == 1.0f);
    defeated(r.w, 3);
    show();
    CHECK(vm.left == 1 && vm.leftRatio == 0.25f);
    r.to(360); // time is up with one alive
    show();
    CHECK(vm.waiting && vm.number == 2 && vm.seconds == 1 && vm.left == 1 && vm.leftRatio == 1.0f);
    r.to(390);
    show();
    CHECK(vm.left == 2 && vm.leftRatio == 1.0f && !vm.timed && vm.seconds == 0); // more than the wave has: a full bar, not a longer one
    defeated(r.w, 2);
    r.next();
    show();
    CHECK(vm.open && vm.done && vm.number == 2 && !vm.waiting && !vm.enemies);
    CHECK(secondsOf(0) == 0 && secondsOf(1) == 1 && secondsOf(30) == 1 && secondsOf(31) == 2 && secondsOf(kNone) == kNone / 30 + 1);

    // The screen uses only fields the view model has, and words both languages have
    std::string ui, en, ko;
    CHECK(mealkit::readTextFile(moduleFolder + "/assets/ui/waves_hud.ui", ui) && mealkit::readTextFile(moduleFolder + "/assets/strings/en.txt", en) &&
          mealkit::readTextFile(moduleFolder + "/assets/strings/ko.txt", ko));
    const mealkit::reflect::TypeInfo& type = mealkit::reflect::typeOf<WavesVm>();
    mealkit::text::LineReader lines(ui, mealkit::text::kUi, "waves_hud.ui");
    mealkit::text::Line line;
    u32 fields = 0, keys = 0;
    while (lines.next(line)) {
        std::string_view rest;
        const std::string_view word = mealkit::text::firstWord(line.text, rest);
        if (word == "visible" || word == "widthRatio") {
            CHECK(type.field(std::string(rest.substr(rest[0] == '!' ? 1 : 0)).c_str()));
            ++fields;
        } else if (word == "key") {
            CHECK(en.find("\n" + std::string(rest) + " = ") != std::string::npos && ko.find("\n" + std::string(rest) + " = ") != std::string::npos);
            ++keys;
        }
    }
    CHECK(lines.errors().empty() && fields == 8 && keys == 5);
    for (const std::string* text : {&en, &ko})
        for (size_t at = text->find('{'); at != std::string::npos; at = text->find('{', at + 1)) {
            const size_t end = text->find_first_of(":}", at);
            CHECK(type.field(text->substr(at + 1, end - at - 1).c_str()));
        }
}

int main() {
    mealkit::reflect::setTickRate(kRate);
    loading();
    timing();
    endings();
    repeating();
    players();
    room();
    noRoomInTheGame();
    sameEverywhere();
    composed();
    editedWhileRunning();
    documented(WAVES_MODULE_DIR);
    hud(WAVES_MODULE_DIR);
    if (g_failed) {
        std::printf("%d check(s) failed\n", g_failed);
        return 1;
    }
    std::printf("waves tests passed\n");
    return 0;
}
