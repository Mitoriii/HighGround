# Achievements

HighGround supports [Recomp Achievements](https://github.com/elripalda/RecompAchievements): started from
[RecompLauncher](https://recomplauncher.com), the game tells the launcher what you have done, and the launcher
unlocks the achievement, shows it and keeps your profile and the leaderboards. Started on its own (from
`swrots.exe` or its launcher), nothing is sent and nothing changes.

The achievements are in English only: a list has one title and one description for each.

## The list

| Achievement | How | Points |
|---|---|---|
| One for each of the 17 story missions, named after it | Complete the mission (the mission end screen) | 5 to 50 |
| The Negotiator | Fully upgrade every skill and Force power as Obi-Wan | 25 |
| The Chosen One | Fully upgrade every skill and Force power as Anakin | 25 |
| Full Roster | Unlock every duelist | 25 |
| Galactic Tour | Unlock every duel arena | 25 |
| Art Collector | Unlock every piece of concept art | 25 |
| One for each of the 5 single-player bonus missions | Complete the bonus mission | 10 |
| Above and Beyond | Complete every single-player bonus mission | 25 |
| Judge Me by My Size, Do You? (bonus) | Win a duel round as Yoda | 10 |
| Stronger Together (bonus) | Complete a cooperative mission | 5 |
| En Garde (bonus) | Play a duel | 5 |
| Help Us, Obi-Wan (bonus) | A secret | 5 |
| Another Happy Landing (bonus) | Complete a cooperative mission online | 10 |
| I Have the High Ground (bonus) | Win a duel online | 10 |
| Now I Am the Master (bonus) | Win a duel between two players on one PC | 10 |

The ones marked bonus count for points but are not needed to master the game: they need a second player or
an online game, or are not for everyone.

During online play a match runs with the host's profile on both PCs, so what that profile has unlocked is not counted, and
a round won as Yoda counts for the player who won it. A cooperative mission
completed online counts for both players, a duel for its winner only: the whole match, not a round. A match the other
player leaves before its end has no winner. On one PC the duel counts whichever of the two players wins, but not
against the computer.

## Ranked and casual

RecompLauncher counts an unlock on its leaderboards (ranked) when it is earned live. With HighGround an unlock
is kept but only casual:

- once the console's cheats have been turned on (the Characters menu needs them), until the game is closed;
- when a saved game already has it as it is loaded (a profile with every duelist, for example).

## For developers

The code is `src/game/achievements.cpp`; the library is in `third_party/rl_achievements/`. The port fires an
event by name, and the list RecompLauncher keeps for the game maps each event to an achievement:
[`tools/achievements/list.json`](../tools/achievements/list.json) is that list (the format is the library's
[SPEC.md](https://github.com/elripalda/RecompAchievements/blob/main/docs/SPEC.md)).

| Event | Fired when |
|---|---|
| `mission_m01` ... `mission_m15` (`m02a`, `m02b`, `m06a`, `m06b`, `m09a`, `m11a`, `m12b`) | the mission end screen gives the mission's unlocks |
| `bonus_bodyguards`, `bonus_grievous`, `bonus_lava`, `bonus_yoda`, `bonus_deathstar` | the menus come back from the mission with "Bonus Mission Cleared" |
| `bonus_all` | the five have been cleared (the port keeps which in `saves\achievements.ini`: the game does not) |
| `skills_obiwan`, `skills_anakin` | the profile has each of the character's 5 combat skills and 7 Force powers at its highest level |
| `all_duelists`, `all_arenas`, `all_concept_art` | the profile has them all unlocked |
| `duel_played`, `duel_won_yoda` | a duel's round starts; a round ends with Yoda the one still standing |
| `coop_played` | a two-player bonus mission started from the menus is completed, on one PC or online |
| `online_coop_cleared` | the menus come back from a two-player mission played online with "Bonus Mission Cleared" (on both PCs) |
| `online_duel_won` | an online duel's match is won by this PC's player |
| `local_duel_won` | a duel's match on one PC is won by one of its two players |
| `cheater` | the console's cheats are turned on |

To test without RecompLauncher, set `RL_ACH_TEST` to the list's path before starting the game: every event is
written to `rl_achievements_test.log` with the achievement it unlocks, and an event the list does not have is
marked PROBLEM. Each event is also a line of `logs\swrots.log` ("Achievements: ...").
