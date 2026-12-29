// Registers waves for module composition (docs/index.md "Designer surface"): a match system, one row of waves for everyone
#include "waves/sim/WavesSystem.h"

#include "mealkit/core/SystemRegistry.h"

#include <cstring>

namespace waves {
namespace {

using mealkit::f32;
using mealkit::systems::Components;
using mealkit::systems::Context;
using mealkit::systems::FileNames;
using mealkit::systems::kNoObject;
using mealkit::systems::SourceFile;

enum Event : u32 { kStarted, kSpawn, kCleared, kTimeUp, kAllCleared };
enum Action : u32 { kStart, kStop, kSkip, kDefeated, kPlayers, kPutBack };

bool read(Book& book, const std::vector<SourceFile>& files, FileNames& names, std::vector<std::string>& errors) {
    const bool ok = load(book, files, errors);
    const auto add = [](std::vector<std::string>& list, const std::string& name) {
        for (const std::string& known : list)
            if (known == name) return;
        list.push_back(name);
    };
    for (u32 w = 0; w < book.count(); ++w) {
        add(names.events, book.names[w]);
        for (const Group& group : book.waves[w].group) {
            if (group.enemy.empty()) continue;
            add(names.events, group.enemy);
            add(names.with, group.enemy); // for putBack
        }
    }
    return ok;
}

// The whole number in a flow row's amount, 0 when there is none (not a number, below 1)
u32 whole(f32 amount) {
    if (!(amount >= 1.0f)) return 0;
    return amount < static_cast<f32>(kMost) ? static_cast<u32>(amount) : kMost;
}

void attach(Context& c, Waves& w, u32) {
    const Book& book = c.dataAs<Book>();
    w.files = book.numbering;
    if (c.tuningAs<Tuning>().autoStart) start(w, book, c.tick);
}

// Waves or enemies added, removed or renamed while the match runs (solo play): the wave it is at begins again. The enemies on the
// map are still there, so they stay counted. Waves that were stopped or are all cleared stay so
void follow(Context& c, Waves& w) {
    const Book& book = c.dataAs<Book>();
    if (w.files == book.numbering) return;
    const Waves before = w;
    const bool running = before.phase == Phase::Waiting || before.phase == Phase::Fighting;
    if (!running && (before.files != numberingOf(Book{}) || !c.tuningAs<Tuning>().autoStart)) { // the first waves there are do begin
        w.files = book.numbering;
        return;
    }
    w = {};
    w.players = before.players;
    w.living = before.living;
    w.files = book.numbering;
    if (!book.count()) return;
    start(w, book, c.tick, !running ? 0 : before.wave < book.count() ? before.wave : book.count() - 1);
    w.living = before.living;
    if (!running) return;
    w.number = before.number;
    w.round = before.round;
}

void stepAll(Context& c, Components<Waves> all) {
    const Book& book = c.dataAs<Book>();
    const Tuning& tuning = c.tuningAs<Tuning>();
    all.forEach([&](Waves& w, u32 slot) {
        follow(c, w);
        const auto tell = [&](u32 event, const char* name) { c.emit(event, slot, kNoObject, 1.0f, name); };
        for (const Change& change : step(w, book, tuning, c.tick)) {
            const char* name = book.names[change.wave].c_str();
            switch (change.what) {
            case What::Started: tell(kStarted, name); break;
            case What::Cleared: tell(kCleared, name); break;
            case What::TimeUp: tell(kTimeUp, name); break;
            case What::AllCleared: tell(kAllCleared, name); break;
            }
        }
        for (const Spawn& s : spawns(w, book)) tell(kSpawn, s.enemy);
    });
}

bool act(Context& c, Waves& w, u32, u32 action, f32 amount) {
    const Book& book = c.dataAs<Book>();
    follow(c, w);
    const u32 n = whole(amount);
    switch (action) {
    case kStart: return n && start(w, book, c.tick, n - 1);
    case kStop: return stop(w);
    case kSkip: return skip(w, c.tick);
    case kDefeated: return defeated(w, n) > 0;
    case kPlayers: return n && setPlayers(w, n);
    case kPutBack: { // Context::name says which enemy
        u32 done = 0;
        while (c.name && done < n) {
            u32 id = kNone;
            for (const Spawn& s : spawns(w, book))
                if (std::strcmp(s.enemy, c.name) == 0) id = s.id;
            if (id == kNone || !putBack(w, book, id, c.tick)) break;
            ++done;
        }
        return done > 0;
    }
    default: return false;
    }
}

} // namespace

MEALKIT_SYSTEM(waves, "waves") {
    system.match = true;
    system.component<Waves>();
    system.tuningType<Tuning>();
    system.files<Book, &read>("waves", ".waves");
    system.events = {"started", "spawn", "cleared", "timeUp", "allCleared"};
    system.actions = {"start", "stop", "skip", "defeated", "players", "putBack"};
    system.named = {"putBack"};
    system.onInit<Waves, &attach>();
    system.onStep<Waves, &stepAll>();
    system.onAct<Waves, &act>();
}

} // namespace waves
