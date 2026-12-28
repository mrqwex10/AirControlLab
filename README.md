# Air Control Lab

A Rocket League training plugin for BakkesMod. It trains air roll and ball control in freeplay, gets harder as you improve, and spends more time on what you are worst at.

![HUD preview](docs/preview.png)

*HUD preview, drawn outside the game.*

## Install

You need Rocket League on Windows and [BakkesMod](https://bakkesmod.com).

1. Download `AirControlLab.zip` from the [latest release](https://github.com/mrqwex10/AirControlLab/releases/latest) and unzip it.
2. Press Windows + R, paste `%APPDATA%\bakkesmod\bakkesmod\plugins` and press Enter. Copy `AirControlLab.dll` into that folder.
3. Start BakkesMod, then start Rocket League without anti-cheat. On Epic: Library, right-click Rocket League, "Launch without Anti-Cheat", then "No" on the notice.
4. In the game press F6 to open the console and enter `plugin load aircontrollab`. To load it every time, also enter `writeplugins`.

BakkesMod does not run with anti-cheat on. To play online, close the game and launch it normally.

## Use

1. Open freeplay.
2. Press F2, open the Plugins tab, pick Air Control Lab and start. `acl_toggle` in the F6 console does the same.
3. Pick your rank on the same page. Diamond and Champion get easier first levels, and SSL starts new drills at level 3. From level 4 on the drills are the same for everyone.
4. Follow the one-line instruction at the top of the screen. The coach picks the drills, or turn it off and pick one yourself.

This is an early version. Bug reports and "this drill feels wrong" are both welcome under [Issues](https://github.com/mrqwex10/AirControlLab/issues).

## Drills

Car drills, trained per roll mode (left, right, switch, no roll), except Match:
- Aim: point the nose into the ring while rolling
- Burst: hold position, rolling only in short bursts; the rests shrink until it becomes Hover
- Hover: hold position while rolling
- Gates: fly through rings while rolling
- Match: a silhouette of a car flies at you; be turned exactly the same way when it arrives. Roll any way you like. It starts with single turns and gets faster, stricter and more twisted

Ball drills, roll however you like:
- Touch: hit the ball on the white spot to send it through a ring
- Catch: meet a pass, touch it softly toward the goal and stay close
- Carry: air dribble toward the goal
- Reset: put all four wheels on the ball, then use the flip to score. The reset passes the attempt, the goal is a bonus. Three setups:
  - Wall: drive up the side wall, jump off and get the reset near the ball's peak
  - Mid boost: start at the side boost and follow the ball up the wall
  - Pop: jump off the side wall around midfield, take a small touch forward, get the reset while the ball falls slowly, then side flip right away to pop it up
- Score: control a pass toward the goal, then finish it in the real goal, straight in or as a double tap off the backboard; the setup changes every time
- Recover: start falling and pointing the wrong way, get back to the ball

In Catch, Carry and Score, staying close only counts while the ball heads for the goal. Passes start on that line and cross it more at higher levels.

Catch, Carry, Score and Recover start without a flip, because in a match it is gone by the time you have settled the ball. Landing or a flip reset gives it back. You can switch the flip on in the settings.

Limited boost ("Limited boost in ball drills" in the settings) gives you one tank per attempt. It is full at level 1 and smaller at higher levels, and the number under your car shows what is left.

Catch and Score can start in the air, driving on the ground, or driving up a side wall ("Start from" in the settings). From the ground and wall you choose when to jump, with a normal flip timer, and each start has its own level.

The coach unlocks Carry at Catch level 2.5 and Score at Catch level 2.5, Reset at Touch and Catch level 2.5, and rolling Hover at Burst level 3. Any drill can be picked by hand in F2 > Plugins.

## Building it yourself

Needs Visual Studio Build Tools 2022 (C++) and BakkesMod installed, which includes the plugin SDK.

- `src/core.h` drills, scoring, levels, coach, stick guide (no game code)
- `src/hud.h` overlay and settings page, `src/audio.h` sounds, `src/plugin.cpp` BakkesMod side
- `build.bat` builds `build/AirControlLab.dll`; copy it to `%APPDATA%\bakkesmod\bakkesmod\plugins`
- `test.bat` flies every drill with a simulated car and ball, `test\audio.bat` checks sound, `preview.bat` renders the HUD to `build/preview_*.png`

Console: `plugin load aircontrollab`, `acl_toggle`, `acl_skip`.
Progress and every attempt are saved in `%APPDATA%\bakkesmod\bakkesmod\data\aircontrollab`.

Uses [Dear ImGui](https://github.com/ocornut/imgui) 1.75 (MIT, see `third_party/imgui/LICENSE.txt`). Not affiliated with Psyonix or Epic Games.
