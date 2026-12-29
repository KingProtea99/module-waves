#pragma once

#include "waves/sim/Waves.h"

// Values for the waves HUD (assets/ui/waves_hud.ui). Fill it every frame with fill().
namespace waves {

MEALKIT_VIEWMODEL(WavesVm) {
    MEALKIT_FIELD(bool, open, false, "Waves are running, or all are cleared");
    MEALKIT_FIELD(bool, done, false, "All waves are cleared");
    MEALKIT_FIELD(u32, number, 0, "Wave number: the one being fought, or the next one during the wait");
    MEALKIT_FIELD(bool, waiting, false, "The wave has not started yet (seconds counts down to it)");
    MEALKIT_FIELD(bool, timed, false, "The next wave comes when seconds are over, whatever is alive");
    MEALKIT_FIELD(u32, seconds, 0, "Seconds to the next wave");
    MEALKIT_FIELD(bool, enemies, false, "There are enemies to defeat");
    MEALKIT_FIELD(u32, left, 0, "Enemies left: alive, or still to come in this wave");
    MEALKIT_FIELD(mealkit::f32, leftRatio, 0.0f, "The same as a part of the wave, 1 to 0 (for a bar)");
};

// Rounded up, so it reads 0 only when the time is over
inline u32 secondsOf(u32 ticks) {
    const u32 rate = mealkit::reflect::tickRate();
    return rate ? ticks / rate + (ticks % rate ? 1u : 0u) : 0u;
}

inline void fill(WavesVm& vm, const Waves& w, const Book& book, const Tuning& tuning, u32 tick) {
    const u32 until = untilNext(w, book, tuning, tick);
    vm.open = w.phase != Phase::Idle;
    vm.done = w.phase == Phase::Done;
    vm.number = w.number;
    vm.waiting = w.phase == Phase::Waiting;
    vm.timed = w.phase == Phase::Fighting && until > 0;
    vm.seconds = secondsOf(until);
    vm.left = enemiesLeft(w);
    vm.enemies = vm.left > 0;
    u32 total = 0;
    for (const Squad& s : w.squads) total += s.total;
    if (total < vm.left) total = vm.left; // some of an earlier wave are still alive
    vm.leftRatio = total ? static_cast<mealkit::f32>(vm.left) / static_cast<mealkit::f32>(total) : 0.0f;
}

} // namespace waves
