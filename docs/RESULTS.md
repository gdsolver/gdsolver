# Results

## v0.9.0: reference values

These are not the release's regression baseline. They are the latest runs in hand when this page was written: the
v0.9.0 release candidate, cold, the whole suite inside one game session, no plan and no solution file to start
from, on GD 2.2091 with Geode 6.0.0, measured on the lab machine — the machine the v0.8.0 numbers come from. The times are for reference only:
other runs were going on the same machine at the same time. Every official and spin-off number below is a result of a package built on the lab machine and run in the game;
the package CI attaches to a release is a clang build, and was not what ran here.

### The 22 official levels

The whole suite twice: with every coin (`--cfg coinroute=1 coins=1`; every level ended with all three coins counted by
the game itself) and for the end of the level alone. A cell reads **with every coin**, then in brackets **the end of the
level alone**; repairs and times read v0.8.0 → v0.9.0 (what a repair is: see *What the numbers are* below).

| # | Level | Repairs, v0.8.0 → v0.9.0 | Time, v0.8.0 → v0.9.0 |
|--:|---|--:|--:|
| 1 | Stereo Madness | 0 → 0 (0 → 0) | 9 s → 11 s (5 s → 6 s) |
| 2 | Back On Track | 0 → 0 (0 → 0) | 6 s → 6 s (4 s → 7 s) |
| 3 | Polargeist | 0 → 0 (0 → 0) | 6 s → 9 s (7 s → 9 s) |
| 4 | Dry Out | 0 → 0 (0 → 0) | 5 s → 6 s (4 s → 7 s) |
| 5 | Base After Base | 0 → 0 (0 → 0) | 5 s → 7 s (6 s → 9 s) |
| 6 | Can't Let Go | 0 → 0 (0 → 0) | 4 s → 7 s (6 s → 7 s) |
| 7 | Jumper | 0 → 0 (0 → 0) | 7 s → 8 s (5 s → 8 s) |
| 8 | Time Machine | 0 → 0 (0 → 0) | 5 s → 8 s (7 s → 8 s) |
| 9 | Cycles | 0 → 0 (0 → 0) | 5 s → 7 s (4 s → 7 s) |
| 10 | xStep | 0 → 0 (0 → 0) | 8 s → 10 s (6 s → 10 s) |
| 11 | Clutterfunk | 0 → 0 (0 → 0) | 10 s → 11 s (7 s → 11 s) |
| 12 | Theory of Everything | 0 → 0 (0 → 0) | 7 s → 9 s (5 s → 6 s) |
| 13 | Electroman Adventures | 0 → 0 (0 → 0) | 6 s → 9 s (6 s → 8 s) |
| 14 | Clubstep | 0 → 0 (0 → 0) | 8 s → 7 s (5 s → 9 s) |
| 15 | Electrodynamix | 0 → 0 (0 → 0) | 5 s → 9 s (6 s → 8 s) |
| 16 | Hexagon Force | 1 → 1 (1 → 1) | 15 s → 20 s (16 s → 23 s) |
| 17 | Blast Processing | 1 → 1 (1 → 1) | 11 s → 14 s (8 s → 12 s) |
| 18 | Theory of Everything 2 | 1 → 1 (1 → 1) | 15 s → 18 s (10 s → 15 s) |
| 19 | Geometrical Dominator | 2 → 2 (2 → 2) | 29 s → 37 s (40 s → 1 m 1 s) |
| 20 | Deadlocked | 5 → 3 (2 → 1) | 1 m 43 s → 1 m 39 s (24 s → 32 s) |
| 21 | Fingerdash | 3 → 3 (1 → 1) | 25 s → 32 s (19 s → 26 s) |
| 22 | Dash | 10 → 10 (7 → 7) | 5 m 22 s → 4 m 2 s (2 m 30 s → 3 m 23 s) |
| | **Total** | **23 → 21** (**15 → 14**) | **10 m 16 s → 9 m 46 s** (**5 m 50 s → 8 m 12 s**) |

In total the 22 went from **23 to 21 repairs with every coin and from 15 to 14 for the end of the level alone**, and from 10 m 16 s to 9 m 46 s and from 5 m 50 s to 8 m 12 s.
With every coin, one level needs fewer repairs (Deadlocked, 5 → 3) and none needs more; for the end of the level alone, one needs fewer (Deadlocked, 2 → 1) and none needs more. Every level ended with all three coins counted by the game.

### The spin-off levels

The official levels of Meltdown, World and SubZero, and The Challenge, run the same way, one game session per set, for the end of the level alone, and the six that have coins
again with every coin. These levels are not in the main game's level list; the suite reads them from level files (cfg `levelfiletype=main leveldir=<dir>`,
one `<id>.lvl` per level), which are not distributed here. Repairs and times read v0.8.0 → v0.9.0.

**The 17, for the end of the level alone**

| Game | # | Level | Repairs, v0.8.0 → v0.9.0 | Time, v0.8.0 → v0.9.0 |
|---|--:|---|--:|--:|
| Meltdown | 1001 | The Seven Seas | 1 → 1 | 10 s → 13 s |
| Meltdown | 1002 | Viking Arena | 1 → 1 | 10 s → 11 s |
| Meltdown | 1003 | Airborne Robots | 1 → 1 | 12 s → 14 s |
| World | 2001 | Payload | 0 → 0 | 3 s → 5 s |
| World | 2002 | Beast Mode | 0 → 0 | 3 s → 4 s |
| World | 2003 | Machina | 0 → 0 | 2 s → 5 s |
| World | 2004 | Years | 0 → 0 | 5 s → 8 s |
| World | 2005 | Frontlines | 0 → 0 | 3 s → 4 s |
| World | 2006 | Space Pirates | 0 → 0 | 4 s → 6 s |
| World | 2007 | Striker | 0 → 0 | 4 s → 5 s |
| World | 2008 | Embers | 3 → 3 | 4 s → 7 s |
| World | 2009 | Round 1 | 0 → 0 | 3 s → 5 s |
| World | 2010 | Monster Dance Off | 0 → 0 | 4 s → 4 s |
| — | 3001 | The Challenge | 0 → 0 | 2 s → 5 s |
| SubZero | 4001 | Press Start | 1 → 1 | 25 s → 28 s |
| SubZero | 4002 | Nock Em | 1 → 11 | 50 s → 3 m 44 s |
| SubZero | 4003 | Power Trip | 5 → 5 | 1 m 30 s → 2 m 35 s |
| | | **Total** | **13 → 23** | **3 m 54 s → 8 m 23 s** |

**The six that have coins, with every coin** (all three coins counted by the game in each)

| Game | # | Level | Repairs, v0.8.0 → v0.9.0 | Time, v0.8.0 → v0.9.0 |
|---|--:|---|--:|--:|
| Meltdown | 1001 | The Seven Seas | 1 → 1 | 10 s → 13 s |
| Meltdown | 1002 | Viking Arena | 1 → 1 | 10 s → 12 s |
| Meltdown | 1003 | Airborne Robots | 1 → 1 | 33 s → 38 s |
| SubZero | 4001 | Press Start | 4 → 20 | 3 m 16 s → 11 m 58 s |
| SubZero | 4002 | Nock Em | 7 → 23 | 7 m 22 s → 14 m 0 s |
| SubZero | 4003 | Power Trip | 6 → 6 | 2 m 51 s → 3 m 10 s |
| | | **Total** | **20 → 52** | **14 m 22 s → 30 m 11 s** |

The 17 went from **13 to 23 repairs** and from 3 m 54 s to 8 m 23 s. The six that have coins, run with every coin, went from 20 to 52 repairs and from 14 m 22 s to 30 m 11 s. For the end of the level alone, fewer repairs: none; more: Nock Em 1 → 11. With every coin, fewer: none; more: Press Start 4 → 20, Nock Em 7 → 23. Each of these is one run; the spin-off levels have no baseline, so a level's count is not known to be reproducible.

### Custom levels

The custom levels were measured for v0.9.0, on the release candidate, as one measurement (unlike v0.8.0's reference values, which were a composite): the same lists of Daily, Weekly and Event levels (the 50 Daily levels, the 50 Weekly levels and all 29 Event levels, read on 2026-11-23: 129 levels), every level solved cold, one game per level, with no seed and no earlier solution, each given up to 5,400 s, four at a time on two machines. **106 of the 129 cleared** (Daily 50 of 50, Weekly 36 of 50, Event 20 of 29), the level's own record unchanged in each of the 106 cleared runs (`level record changed: none`; the 22 levels that ran out of time were stopped at the limit, before the end-of-run record audit, so it was not taken for them, and the one that stopped by itself read `none`). One build and one limit for all 129 levels, where v0.8.0's 90 of 129 was a re-measurement with a 1,200 s limit plus individual re-runs of 8 levels, the 4 not re-run counted as not cleared. No level that had cleared in the measurement just before it (2026-12-05, with another limit) failed to clear in this one. The times are for reference only (four solves side by side on each machine). The levels are other people's work and appear only as a count, as in [CUSTOM_LEVELS.md](CUSTOM_LEVELS.md).

### What the numbers are

**Repairs** is how many times the loop had to go back: solve, replay, die,
re-anchor on the game's real state, solve the tail. `0` means the very first
plan the DP produced cleared the level. Each one is split by what the loop's
recorder found when it replayed the dead plan in the model against what the game
did:

* **divergence** — the model and the game had come apart before the death: the
  first difference the recorder found in position or velocity is over 0.01. The
  model is wrong there, and the repair is the game correcting it.
* **search** — the two agreed up to the death. The model, given what the game
  showed, dies there too; the plan was wrong, not the model — typically a route
  that only looked open because the moving geometry past the last replay was not
  yet recorded, or a plan that dies in the model's own walk of it.

On the official levels of v0.7.0's run, all 17 repairs without coins and 26 of the 27 with
them were search. For a given build the count is normally reproducible: `py/cold_regress.py` prints
each level's count against `data/cold_baseline.json`
(`data/cold_baseline_coins.json` for a coin run), and a change is reported, not
failed. The `[fp]` line each round prints is compared with the baseline run's
separately when a release is accepted.

It is not a fidelity score. It counts what the loop had to do, and that depends
on which corridor the search happens to walk as much as on where the model is
wrong — the search is deepest-first, so touching one rule reorders the frontier
and the run takes a different route. Making the model *more* correct can raise
it: closing a route the model only believed in sends the search off to find the
real one.

**Time** counts everything from the level being built to the solution being written (the game's own start-up is
not in it). Read the clock as a guide and not as a contract: it is not what the regression compares, and a
level's time is read from outside the game about once a second.
