# Enemy waves

Waves of enemies for co-op and survival games. You write who comes, how many, how fast and from where; the module counts down, asks for the enemies one by one and notices when a wave is over. It works with any kind of enemy, because your game makes them.
- Version 0.1.0, engine 0.9.74, no other source modules needed
- State: `waves::Waves` (whole numbers only: it is hashed, saved in snapshots and rewound like other state)
- Simulation: `sim/Waves.h` (files and rules), `sim/WavesSystem.h` (module composition), screen: `view/WavesView.h`
- UI: `modules/waves/ui/waves_hud.ui` (view model `waves::WavesVm`)

## In the editor

[Modules] > waves > **Demo**, once the project's game code is built. Two gates send three waves at a tower. Skip a wait, add players, allow fewer enemies at once or give the game too little room for them, and see what the waves do. The window ends with the code a game needs for it.

![The waves demo](images/demo.png)

## Writing waves

Make a file such as `assets/waves/arena.waves` in your project. The waves are played from top to bottom. With several files, they are played file after file, in the order of their names. At most 64 waves in all.

```
@format waves 1

wave scouts
  group[0].enemy grunt
  group[0].count 6
  group[0].perPlayer 3

wave pincer
  wait 10
  group[0].enemy grunt
  group[0].count 8
  group[0].every 0.5
  group[0].place west
  group[1].enemy runner
  group[1].count 5
  group[1].delay 4
  group[1].place east

wave boss
  wait 15
  timeLimit 120
  group[0].enemy brute
  group[1].enemy grunt
  group[1].count 20
  group[1].perPlayer 10
  group[1].every 2
```

| Field | Meaning |
|---|---|
| `wait` | Seconds before the wave starts, counted from the end of the one before (5 when left out) |
| `ends` | `Defeated`: when no enemy is left (when left out). `Spawned`: as soon as all have appeared, so the next wait runs while players still fight |
| `timeLimit` | Seconds after which the next wave comes anyway, 0: never (when left out). Enemies that had not appeared by then don't come any more; the living ones stay |
| `group[n].enemy` | Which enemy, by a name your game knows. A wave has up to four groups, `group[0]` to `group[3]` |
| `group[n].count` | How many (1 when left out, at most 10000) |
| `group[n].perPlayer` | This many more for each player after the first |
| `group[n].every` | Seconds between two of the group (1 when left out), 0: all at once |
| `group[n].delay` | The group begins this many seconds after the wave |
| `group[n].place` | Where, by a name your game knows, such as a gate. Empty: your game decides |

The settings for all waves together are in `game.compose`, under `use waves`:

| Setting | Meaning |
|---|---|
| `autoStart` | `true` (when left out): the waves start with the match. `false`: they wait for the action `start` |
| `maxAlive` | At most this many enemies alive at once, 0: no limit. Further ones wait until there is room, and the groups take turns |
| `repeatFrom` | After the last wave go on from this one: 1 is the first wave. 0: the waves end |
| `growth` | Percent more enemies each time the waves repeat. With 50, a group of 10 is 15 in the second round and 20 in the third |

## Adding

```
tools\module.ps1 add -Project <your project> waves
```

For a game that runs its modules with `game.compose` (engine docs/MODULES.md "Composition"), add the system to the match:

```
kind Match
  use waves
    maxAlive 30

order
  waves
  flow
```

Then make the enemies it asks for, right after the systems step:

```cpp
#include "waves/sim/WavesSystem.h"

runner.step(state.parts, tick);
if (waves::Waves* w = waves::editWaves(state.parts)) {
    const waves::Book& book = *runner.fileData<waves::Book>("waves");
    for (const waves::Spawn& s : waves::spawns(*w, book))
        if (!spawnEnemy(s.enemy, s.place)) waves::putBack(*w, book, s.id, tick);   // your function; false: no room now
}
```

Tell it when an enemy is gone, whatever the reason: defeated, fallen off the map or removed. Do it with a flow row (below) or in code:

```cpp
runner.actMatch(state.parts, "waves", "defeated", 1.0f, tick);
runner.actMatch(state.parts, "waves", "players", static_cast<f32>(playerCount), tick);   // before the step, whenever it may have changed
```

Without composition, keep the state yourself and call the same functions:

```cpp
#include "waves/sim/Waves.h"
MEALKIT_FIELD(waves::Waves, waves, {}, "Waves");         // in WorldState
MEALKIT_FIELD(waves::Tuning, waves, {}, "Waves");        // in Tuning
waves::Book book;                                        // in World, beside the tables (not state)

// In app/, where the match data is read
std::vector<mealkit::systems::SourceFile> files;
for (const mealkit::AssetFile& f : mealkit::listAssetFiles("waves", ".waves")) {
    files.push_back({f.asset, {}});
    mealkit::readTextFile(f.path, files.back().text);
}
std::vector<std::string> errors;
if (!waves::load(world.book, files, errors)) report(errors);   // they name the file, the line and what is wrong

// At match start, then every tick
waves::start(state.waves, book, tick);
for (const waves::Change& c : waves::step(state.waves, book, tuning.waves, tick)) onWave(c);
for (const waves::Spawn& s : waves::spawns(state.waves, book))
    if (!spawnEnemy(s.enemy, s.place)) waves::putBack(state.waves, book, s.id, tick);

// Where an enemy is gone
waves::defeated(state.waves);
```

## When there is no room

Your game may be unable to make an enemy at that moment, because its `Pool` is full. There are two answers:

- `putBack`: not now. The wave asks for this enemy again a second later (or after the group's `every`, when that is longer), and doesn't end before it has come (a time limit still ends it).
- `defeated`: never mind. The enemy counts as gone.

Doing neither would leave the wave waiting for an enemy that doesn't exist. Better than both is a `maxAlive` your `Pool` has room for: then it doesn't happen.

## The HUD

```cpp
#include "waves/view/WavesView.h"
if (const waves::Waves* w = waves::wavesOf(state.parts))
    waves::fill(vm, *w, *runner.fileData<waves::Book>("waves"), *runner.matchSettings<waves::Tuning>("waves"), tick);
```

![The HUD during a wait and during a wave with a time limit](images/hud.png)

It shows the wave's number, the enemies left with a bar, and the seconds to the next wave. Put `use waves modules/waves/ui/waves_hud.ui` in your HUD, or copy the file to change its look. Its words are in `modules/waves/strings`; a line with the same key in your project's strings wins. The number goes on counting when the waves repeat.

## Designer surface

System `waves`, for module composition. Its waves are the files `assets/waves/*.waves`.

```
row round_begins
when matchflow.roundStart
run waves.start

row round_ends
when matchflow.roundEnd
run waves.stop

row enemy_gone
when health.died
from enemy
run waves.defeated

row players_ready
when objects.trigger.enter
from ready_plate
run waves.skip

row boss_beaten
when waves.cleared
from boss
run quest.count
with defend_the_camp
```

With the first two rows, write `autoStart false` under `use waves`. `from enemy` keeps the deaths of players out: name the enemies' slots once after `setup`, with `runner.tag("Enemy", slot, "enemy")` for each slot of their `Pool`. If only enemies have `health`, leave `from` out.

| | |
|---|---|
| Attaches to | the match (`kind Match`) |
| Numbers | `autoStart`, `maxAlive`, `repeatFrom`, `growth` |
| Rows | `assets/waves/*.waves` |
| Scene objects | none: `place` is a name your game finds in its scene |
| Events | `started`, `cleared` (it ended the way its `ends` says), `timeUp` (its time limit ended it), `allCleared` (after the last wave). `from` picks a wave by name. `spawn` comes once for each enemy asked for, `from` picks the enemy |
| Actions | `start` (`amount`: with which wave, 1 is the first), `stop`, `skip` (ends the wait), `defeated` (`amount`: how many), `players` (`amount`: how many play), `putBack` (`with`: which enemy, `amount`: how many of this tick's) |
| UI bindings | `waves::WavesVm`: `open`, `done`, `number`, `waiting`, `timed`, `seconds`, `enemies`, `left`, `leftRatio` |
| Rule conditions and effects | none |

A mistake in a file is named with the line of its wave when the match starts, and then there are no waves rather than half of them. While a match runs in the editor, edited numbers count from the next wave on (`every` and `ends` at once). Adding, removing or renaming a wave or an enemy begins the wave at the current place in the order again. Waves that were stopped, or are all cleared, stay so until the action `start`.

## Rules

- A wave takes the number of players it starts with. Someone who joins or leaves during it changes the next one.
- Enemies left over from an earlier wave (after a time limit, or with `ends Spawned`) still count: a wave that ends when all are defeated waits for them too.
- The last wave, when nothing repeats, always ends with its enemies defeated, whatever its `ends` and `timeLimit` say. So `allCleared` means the players have won.
- `defeated` never counts more enemies than are alive. Further calls do nothing.
- `start` does nothing while waves are running. `start` and `stop` forget the living enemies: take them off the map too, or their defeats count for the new ones.
- A wave without enemies (only `perPlayer`, and one player) ends in the tick it starts.
- At most 32 enemies are asked for in one tick; the rest follows in the next ticks.
- Group sizes are rounded down after `growth` and are at most 10000. At most 64 players count.
- An `amount` that is not a number, or below 1, does nothing. Fractions are cut off.

## Reference

| Function | What it does |
|---|---|
| `load`, `problems` | Files to a `Book`, with what is wrong in them; the same check for one wave made in code |
| `start`, `stop`, `skip` | Beginning, ending, and ending the wait |
| `step` | Every tick. Returns what happened: `Started`, `Cleared`, `TimeUp`, `AllCleared` |
| `spawns` | The enemies to make after this step |
| `defeated`, `putBack` | What became of them |
| `setPlayers` | How many are playing |
| `enemiesLeft`, `notSpawned`, `untilNext`, `nextWave`, `sizeOf` | Queries |
| `wavesOf`, `editWaves` (`WavesSystem.h`) | The composed system's state, for view code and for rules |
| `fill`, `secondsOf` (`WavesView.h`) | HUD values |

## Version history

- 0.1.1: the game text in Japanese, Chinese (Simplified and Traditional), Spanish, French, German and Brazilian Portuguese (machine translated)
- 0.1.0: first version
