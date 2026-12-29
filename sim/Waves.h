#pragma once

#include "mealkit/core/Hash.h"
#include "mealkit/core/Reflect.h"
#include "mealkit/core/SystemRegistry.h"
#include "mealkit/core/TextFormat.h"
#include "mealkit/sim/TickTimer.h"

#include <string>
#include <string_view>
#include <vector>

// Waves of enemies (docs/index.md): which enemies appear, how many and when. The waves are text files (load() turns them into a Book,
// kept beside the state and not part of it). The state (Waves) goes in WorldState and holds only integers.
// This module only asks for enemies: after step() the game makes the ones in spawns(), and calls defeated() when one is gone.
namespace waves {

using mealkit::u32;
using mealkit::u64;
using mealkit::u8;

inline constexpr u32 kMaxWaves = 64;
inline constexpr u32 kMaxGroups = 4;
inline constexpr u32 kMaxSpawns = 32;   // asked for in one tick; the rest follows in the next ones
inline constexpr u32 kMaxPlayers = 64;
inline constexpr u32 kMost = 10000;     // enemies of one group, and enemies alive
inline constexpr u32 kLongest = 86400;  // seconds a time in a file may be
inline constexpr u32 kNone = 0xFFFFFFFFu;

// ---------------------------------------------------------------- What a designer writes

MEALKIT_ENUM(Ends, u8, Defeated, Spawned)

MEALKIT_STRUCT(Group) {
    MEALKIT_FIELD(std::string, enemy, "", "Enemy, by the name the game knows (empty: this group isn't used)");
    MEALKIT_FIELD(u32, count, 1, "How many");
    MEALKIT_FIELD(u32, perPlayer, 0, "More for each player after the first");
    MEALKIT_FIELD(mealkit::Ticks, every, mealkit::Ticks::seconds(1.0f), "Time between two of them (s, 0: all at once)");
    MEALKIT_FIELD(mealkit::Ticks, delay, {}, "First one this long after the wave starts (s)");
    MEALKIT_FIELD(std::string, place, "", "Where, by a name the game knows (empty: the game decides)");
};

MEALKIT_STRUCT(Wave) {
    MEALKIT_FIELD(mealkit::Ticks, wait, mealkit::Ticks::seconds(5.0f), "Wait before it starts (s)");
    MEALKIT_FIELD(Ends, ends, Ends::Defeated, "Ends when all enemies are defeated, or when all have been spawned");
    MEALKIT_FIELD(mealkit::Ticks, timeLimit, {}, "The next wave comes after this long anyway (s, 0: never)");
    MEALKIT_ARRAY(Group, kMaxGroups, group, "Groups");
};

// For all waves together (the settings under `use waves` in game.compose)
MEALKIT_STRUCT(Tuning) {
    MEALKIT_FIELD(bool, autoStart, true, "Starts with the match (off: the start action does it)");
    MEALKIT_FIELD(u32, maxAlive, 0, "Most enemies alive at once, further ones wait (0: no limit)");
    MEALKIT_FIELD(u32, repeatFrom, 0, "After the last wave go on from this one, 1 = the first (0: the waves end)");
    MEALKIT_FIELD(u32, growth, 0, "More enemies each time the waves repeat (%)");
};

// The waves in play order. Read-only while a match runs
struct Book {
    std::vector<std::string> names;
    std::vector<Wave> waves;
    u32 numbering = 0; // changes when waves or enemies are added, removed or renamed, not when a number is edited

    u32 count() const { return static_cast<u32>(waves.size()); }
};

// ---------------------------------------------------------------- State

// Waiting: counts down to a wave. Done: the last wave is over and nothing repeats.
MEALKIT_ENUM(Phase, u8, Idle, Waiting, Fighting, Done)

MEALKIT_STRUCT(Squad) {
    MEALKIT_FIELD(u32, total, 0, "Enemies in this wave");
    MEALKIT_FIELD(u32, spawned, 0, "Asked for so far");
    MEALKIT_FIELD(mealkit::sim::TickTimer, next, {}, "Next one at");
};

MEALKIT_STRUCT(Waves) {
    MEALKIT_FIELD(Phase, phase, Phase::Idle, "Phase");
    MEALKIT_FIELD(u32, wave, 0, "Wave (index in the files)");
    MEALKIT_FIELD(u32, number, 0, "Wave number shown to players, goes on counting when waves repeat");
    MEALKIT_FIELD(u32, round, 0, "How often the waves have repeated");
    MEALKIT_FIELD(mealkit::sim::TickTimer, until, {}, "Waiting: the wave starts at. Fighting: the time limit (0: none)");
    MEALKIT_FIELD(u32, living, 0, "Enemies alive");
    MEALKIT_FIELD(u32, players, 1, "Players");
    MEALKIT_ARRAY(Squad, kMaxGroups, squads, "Groups");
    MEALKIT_LIST(u32, asked, kMaxSpawns, "Asked for in this tick (read with spawns)");
    MEALKIT_FIELD(u32, files, 0, "Which files the numbers belong to");
};

// ---------------------------------------------------------------- What happened

MEALKIT_ENUM(What, u8, Started, Cleared, TimeUp, AllCleared)

struct Change {
    What what = What::Started;
    u32 wave = kNone;
};

// The changes of one step, in the order they happened
struct Changes {
    static constexpr u32 kCapacity = 3; // a wave without enemies starts, ends and was the last one
    Change change[kCapacity];
    u32 count = 0;

    void add(What what, u32 wave) {
        if (count < kCapacity) change[count++] = {what, wave};
    }
    const Change* begin() const { return change; }
    const Change* end() const { return change + count; }
    explicit operator bool() const { return count > 0; }
};

// One enemy to make. The names point into the Book
struct Spawn {
    const char* enemy = "";
    const char* place = "";
    u32 id = kNone; // for putBack
};

struct Spawns {
    Spawn spawn[kMaxSpawns];
    u32 count = 0;

    const Spawn* begin() const { return spawn; }
    const Spawn* end() const { return spawn + count; }
};

// ---------------------------------------------------------------- Loading

// What is wrong with a wave, "" when nothing is. For waves made in code; load() asks it for those in files
inline std::string problems(const Wave& wave) {
    std::string out;
    const auto say = [&](const std::string& text) { out += (out.empty() ? "" : "; ") + text; };
    if (wave.ends != Ends::Defeated && wave.ends != Ends::Spawned) say("ends is Defeated or Spawned");
    bool any = false;
    for (u32 g = 0; g < kMaxGroups; ++g) {
        const Group& group = wave.group[g];
        if (group.enemy.empty()) continue;
        any = true;
        const std::string where = "group[" + std::to_string(g) + "]";
        if (group.count > kMost || group.perPlayer > kMost) say(where + ": count and perPlayer are at most " + std::to_string(kMost));
        else if (!group.count && !group.perPlayer) say(where + ": its count is 0");
    }
    if (!any) say("it has no enemies: write group[0].enemy");
    return out;
}

// For Book::numbering. load() does it
inline u32 numberingOf(const Book& book) {
    mealkit::Hasher h;
    for (u32 w = 0; w < book.count(); ++w) {
        h.bytes(book.names[w].data(), book.names[w].size() + 1);
        for (const Group& group : book.waves[w].group) h.bytes(group.enemy.data(), group.enemy.size() + 1);
    }
    h.add(book.count());
    return static_cast<u32>(h.value ^ (h.value >> 32));
}

// Reads the waves of all files, one file after the other. false (errors name the file and line) leaves the book empty: no waves
// rather than half of them.
inline bool load(Book& book, const std::vector<mealkit::systems::SourceFile>& files, std::vector<std::string>& errors) {
    constexpr mealkit::text::Format format{"waves", 1};
    book = {};
    const size_t before = errors.size();
    for (const mealkit::systems::SourceFile& f : files) {
        std::vector<mealkit::text::Block> blocks;
        mealkit::text::readBlocks(f.text, format, f.asset, "wave", blocks, errors);
        for (const mealkit::text::Block& b : blocks) {
            const auto say = [&](const std::string& text) { errors.push_back(f.asset + "(" + std::to_string(b.line) + "): wave " + b.name + ": " + text); };
            if (!b.args.empty()) say("a wave's name is one word");
            for (const std::string& name : book.names)
                if (name == b.name) say("another file has a wave of this name too");
            Wave wave;
            std::string warnings;
            mealkit::reflect::fromText(mealkit::reflect::typeOf<Wave>(), &wave, b.fields, &warnings);
            if (!warnings.empty()) say(warnings);
            u32 lost = 0; // groups with settings but no enemy, one bit each
            for (size_t i = 0; i < b.fields.size(); ++i) {
                const std::string& path = b.fields[i].first;
                const std::string& text = b.fields[i].second;
                for (size_t earlier = 0; earlier < i; ++earlier)
                    if (b.fields[earlier].first == path) {
                        say(path + " is written twice"); // a copied line: the first one would be gone without a word
                        break;
                    }
                const std::string_view field = std::string_view(path).substr(path.rfind('.') + 1); // npos + 1 = 0
                if (field == "wait" || field == "timeLimit" || field == "every" || field == "delay") {
                    mealkit::f32 seconds = 0.0f;
                    if (mealkit::text::parseNumber(text, seconds) && !(seconds >= 0.0f && seconds <= static_cast<mealkit::f32>(kLongest)))
                        say(path + " is from 0 to " + std::to_string(kLongest) + " seconds");
                }
                for (u32 g = 0; g < kMaxGroups; ++g)
                    if (wave.group[g].enemy.empty() && path.rfind("group[" + std::to_string(g) + "].", 0) == 0) lost |= 1u << g;
            }
            for (u32 g = 0; g < kMaxGroups; ++g) // a group nobody would miss is the worst kind of mistake
                if ((lost >> g & 1u) && warnings.empty()) say("group[" + std::to_string(g) + "] has no enemy");
            if (const std::string wrong = problems(wave); !wrong.empty()) say(wrong);
            book.names.push_back(b.name);
            book.waves.push_back(std::move(wave));
        }
    }
    if (book.count() > kMaxWaves) errors.push_back("waves: " + std::to_string(book.count()) + " waves, at most " + std::to_string(kMaxWaves));
    const bool ok = errors.size() == before;
    if (!ok) book = {};
    book.numbering = numberingOf(book);
    return ok;
}

// ---------------------------------------------------------------- Questions

// Enemies of a group: for this many players, after this many repeats. Rounded down, never more than kMost
inline u32 sizeOf(const Group& group, u32 players, u32 round, u32 growth) {
    if (group.enemy.empty()) return 0;
    const u64 more = players > 1 ? (players < kMaxPlayers ? players : kMaxPlayers) - 1u : 0u;
    const u64 base = static_cast<u64>(group.count < kMost ? group.count : kMost) + (group.perPlayer < kMost ? group.perPlayer : kMost) * more;
    u64 percent = 100u + static_cast<u64>(growth) * round;
    if (percent > 100u * u64{kMost}) percent = 100u * u64{kMost};
    const u64 size = base * percent / 100u;
    return size < kMost ? static_cast<u32>(size) : kMost;
}

// The wave after this one, kNone when it is the last
inline u32 nextWave(const Book& book, const Tuning& tuning, u32 wave) {
    if (wave + 1 < book.count()) return wave + 1;
    if (!tuning.repeatFrom || !book.count()) return kNone;
    return (tuning.repeatFrom < book.count() ? tuning.repeatFrom : book.count()) - 1;
}

inline u32 notSpawned(const Waves& w) {
    u32 n = 0;
    for (const Squad& s : w.squads) n += s.total - s.spawned;
    return n;
}

// Enemies players still have to defeat: alive, or yet to come in this wave
inline u32 enemiesLeft(const Waves& w) { return w.living + notSpawned(w); }

// Ticks until the next wave comes by itself: the wait, or what is left of the time limit. 0: that isn't known
inline u32 untilNext(const Waves& w, const Book& book, const Tuning& tuning, u32 tick) {
    if (w.phase == Phase::Waiting) return w.until.remaining(tick);
    if (w.phase == Phase::Fighting && w.until.readyTick && nextWave(book, tuning, w.wave) != kNone) return w.until.remaining(tick);
    return 0;
}

// What the game has to make after this step
inline Spawns spawns(const Waves& w, const Book& book) {
    Spawns out;
    for (u32 i = 0; i < w.askedCount && i < kMaxSpawns; ++i) {
        const u32 id = w.asked[i];
        if (id / kMaxGroups >= book.count()) continue;
        const Group& group = book.waves[id / kMaxGroups].group[id % kMaxGroups];
        out.spawn[out.count++] = {group.enemy.c_str(), group.place.c_str(), id};
    }
    return out;
}

// ---------------------------------------------------------------- Rules

// Begins with this wave's wait. Nothing happens while waves are running. Enemies of an earlier run are no longer counted: the game
// takes them off the map, or their defeats would count for the new ones.
inline bool start(Waves& w, const Book& book, u32 tick, u32 wave = 0) {
    if (w.phase == Phase::Waiting || w.phase == Phase::Fighting || wave >= book.count()) return false;
    const u32 players = w.players, files = w.files;
    w = {};
    w.players = players;
    w.files = files;
    w.phase = Phase::Waiting;
    w.wave = wave;
    w.number = wave + 1;
    w.until.start(tick, book.waves[wave].wait.value);
    return true;
}

// Ends everything, as if it had never started
inline bool stop(Waves& w) {
    if (w.phase == Phase::Idle) return false;
    const u32 players = w.players, files = w.files;
    w = {};
    w.players = players;
    w.files = files;
    return true;
}

// Ends the wait: the wave starts with the next step
inline bool skip(Waves& w, u32 tick) {
    if (w.phase != Phase::Waiting || w.until.ready(tick)) return false;
    w.until.start(tick, 0);
    return true;
}

// Enemies are gone (defeated, fallen off the map, removed). Returns how many counted: never more than are alive
inline u32 defeated(Waves& w, u32 count = 1) {
    const u32 n = count < w.living ? count : w.living;
    w.living -= n;
    return n;
}

// How many are playing. A wave takes the number it starts with, so a change counts from the next one on
inline bool setPlayers(Waves& w, u32 players) {
    const u32 n = players < 1 ? 1 : players < kMaxPlayers ? players : kMaxPlayers;
    if (w.players == n) return false;
    w.players = n;
    return true;
}

// The game could not make this enemy now (its Pool is full): the wave asks for it again a second later, or after the group's own
// time when that is longer. Only for a spawn of the last step. To give the enemy up instead, call defeated().
inline bool putBack(Waves& w, const Book& book, u32 id, u32 tick) {
    for (u32 i = 0; i < w.askedCount && i < kMaxSpawns; ++i) {
        if (w.asked[i] != id) continue;
        Squad& s = w.squads[id % kMaxGroups];
        if (!w.living || !s.spawned || id / kMaxGroups >= book.count()) return false;
        --w.living;
        --s.spawned;
        const u32 second = mealkit::Ticks::seconds(1.0f), every = book.waves[id / kMaxGroups].group[id % kMaxGroups].every;
        s.next.start(tick, every > second ? every : second);
        --w.askedCount;
        for (; i < w.askedCount; ++i) w.asked[i] = w.asked[i + 1];
        return true;
    }
    return false;
}

namespace detail {

inline void begin(Waves& w, const Book& book, const Tuning& tuning, u32 tick) {
    const Wave& wave = book.waves[w.wave];
    w.phase = Phase::Fighting;
    w.until = {};
    if (wave.timeLimit.value) w.until.start(tick, wave.timeLimit.value);
    for (u32 g = 0; g < kMaxGroups; ++g) {
        w.squads[g] = {};
        w.squads[g].total = sizeOf(wave.group[g], w.players, w.round, tuning.growth);
        w.squads[g].next.start(tick, wave.group[g].delay.value);
    }
}

// The group whose turn it is: the one waiting longest, then the one with fewer enemies so far. So a big group can't keep a small
// one out while enemies wait for room under the limit
inline u32 turn(const Waves& w, u32 tick) {
    u32 best = kNone;
    for (u32 g = 0; g < kMaxGroups; ++g) {
        const Squad& s = w.squads[g];
        if (s.spawned >= s.total || !s.next.ready(tick)) continue;
        if (best == kNone || s.next.readyTick < w.squads[best].next.readyTick ||
            (s.next.readyTick == w.squads[best].next.readyTick && s.spawned < w.squads[best].spawned))
            best = g;
    }
    return best;
}

} // namespace detail

// Once per tick. At most one wave starts and ends in a tick
inline Changes step(Waves& w, const Book& book, const Tuning& tuning, u32 tick) {
    Changes changes;
    w.askedCount = 0;
    if (w.phase != Phase::Waiting && w.phase != Phase::Fighting) return changes;
    if (w.wave >= book.count()) { // another book than it started with
        stop(w);
        return changes;
    }
    if (w.phase == Phase::Waiting) {
        if (!w.until.ready(tick)) return changes;
        detail::begin(w, book, tuning, tick);
        changes.add(What::Started, w.wave);
    }

    // The last wave always ends with its enemies defeated, whatever it says: "all cleared" means the players have won
    const Wave& wave = book.waves[w.wave];
    const u32 next = nextWave(book, tuning, w.wave);
    const bool cleared = !notSpawned(w) && (!w.living || (wave.ends == Ends::Spawned && next != kNone));
    if (cleared || (w.until.readyTick && w.until.ready(tick) && next != kNone)) {
        changes.add(cleared ? What::Cleared : What::TimeUp, w.wave);
        w.squads = {}; // what a time limit cut off doesn't come any more
        w.until = {};
        if (next == kNone) {
            w.phase = Phase::Done;
            changes.add(What::AllCleared, w.wave);
            return changes;
        }
        if (next <= w.wave && w.round < kNone) ++w.round;
        if (w.number < kNone) ++w.number;
        w.phase = Phase::Waiting;
        w.wave = next;
        w.until.start(tick, book.waves[next].wait.value);
        return changes;
    }

    const u32 room = tuning.maxAlive && tuning.maxAlive < kMost ? tuning.maxAlive : kMost;
    while (w.living < room && w.askedCount < kMaxSpawns) {
        const u32 g = detail::turn(w, tick);
        if (g == kNone) break;
        ++w.living;
        ++w.squads[g].spawned;
        w.squads[g].next.start(tick, wave.group[g].every.value);
        w.asked[w.askedCount++] = w.wave * kMaxGroups + g;
    }
    return changes;
}

} // namespace waves
