# Afterimage - Difficulty Multipliers v1.0.0

**Download:** [v1.0.0 on the Releases page](https://github.com/Kejczo/Mods/releases/tag/Afterimage-DifficultyMultipliers-v1.0.0) (the `.zip` under Assets)

Makes Afterimage harder (or easier): set how much damage you deal and how much
damage you take in a simple .ini file. Default: you deal 0.5x, you take 2x.

## What it does

- DamageDealt multiplies all damage you deal to enemies and bosses: weapons,
  skills, spells, projectiles and your summons/pets.
- DamageTaken multiplies all damage enemies and bosses deal to you: attacks,
  projectiles and touching an enemy.
- HazardDamageTaken multiplies the damage of spikes and other traps (they take
  a percentage of your max HP). By default it uses the DamageTaken value.
- Not changed: healing, HP costs of your own skills and items, breakable
  objects and walls, damage between enemies.
- The multiplier is applied to each hit before the game's own damage
  reactions, so everything stays consistent: bosses still change phase at the
  same HP percentage, parries/counters and "damage fixed to 1" effects work as
  usual, and life-drain effects (yours and the bosses') use the multiplied
  damage.
- The game rounds every hit up to a whole number, so small hits can't go
  below 1. Example at DamageDealt=0.5: an early sword hit of 3.4 becomes 1.7
  and takes 2 HP (4 HP without the mod).
- Works on any difficulty. On Normal the game's own Normal-mode damage
  adjustments are applied on top of the mod; on Hard the game adds none, so
  only the mod's values count.
- Cost: one quick check per frame, nothing measurable.

## Installation

1. Open the game folder: in Steam, right-click Afterimage > Manage > Browse
   local files.
   (Usually C:\Program Files (x86)\Steam\steamapps\common\Afterimage)
2. Extract the zip into that folder. The mod files go to
   Afterimage\Binaries\Win64 (next to Afterimage-Win64-Shipping.exe):
   ```
   xinput1_3.dll
   AfterimageDifficulty.lua
   AfterimageDifficulty.ini
   ```
   If you copy them by hand, put all three into Afterimage\Binaries\Win64.
3. Start the game. To check that the mod is active, open
   Afterimage\Binaries\Win64\AfterimageDifficulty.log after the title screen
   appears: it should contain a line like
   ```
   damage hooks installed: DamageDealt=0.5 DamageTaken=2 HazardDamageTaken=2
   ```

## Configuration (AfterimageDifficulty.ini)

```
[Difficulty]
Enabled=1             1 = mod on, 0 = mod off
DamageDealt=0.5       multiplier for damage you deal to enemies and bosses
DamageTaken=2.0       multiplier for damage enemies and bosses deal to you
HazardDamageTaken=-1  multiplier for spikes/traps; -1 = same as DamageTaken
```

```
[Debug]
Log=1                 1 = write AfterimageDifficulty.log (a few lines)
Debug=0               1 = also log every hit (original and new damage)
```

1.0 means normal damage. Values from 0 to 100 are allowed (decimals with a
dot, e.g. 0.75); invalid values count as 1.0. Changes take effect the next
time the game starts. The ini file is optional; without it the values above
are used. Comments in the file must be on their own lines (starting with ;).

Some ideas:
```
Harder:          DamageDealt=0.5  DamageTaken=2.0   (default)
Glass cannon:    DamageDealt=1.0  DamageTaken=3.0
Damage sponges:  DamageDealt=0.33 DamageTaken=1.0
Easier:          DamageDealt=1.5  DamageTaken=0.5
```

## Uninstall

Delete xinput1_3.dll, AfterimageDifficulty.lua, AfterimageDifficulty.ini and
AfterimageDifficulty.log from Afterimage\Binaries\Win64 (and this readme from
the game folder). The mod does not modify any game files or saves, so it can
be added or removed at any time; the game is back to normal on the next start.

## Compatibility

- Made for the Steam version of Afterimage for Windows (Steam build 14404437,
  December 2026). Tested on Hard with the default values. Other versions are
  untested. If an update changes the parts of the game the mod needs, the
  mod does not find them, stays inactive and writes an ERROR line to the log
  instead of breaking the game.
- Only one xinput1_3.dll can be in Binaries\Win64. Do not combine the mod with
  another mod that also installs its own xinput1_3.dll there.
- Gamepads keep working: xinput1_3.dll passes all controller calls on to
  Windows' own XInput library.
- Linux / Steam Deck (Proton), untested: Proton needs a DLL override. Set the
  game's launch options to:
   ```
   WINEDLLOVERRIDES="xinput1_3=n,b" %command%
   ```

## FAQ

**My antivirus complains about xinput1_3.dll.**

The mod uses a proxy DLL that the game loads instead of the Windows
controller library xinput1_3.dll. It forwards all controller calls to the
real one and loads AfterimageDifficulty.lua into the game. Heuristic
scanners sometimes flag this technique. The full source code is in this folder.

**Nothing changed in the game.**

Check that the three files are in Afterimage\Binaries\Win64 (not in the
top game folder) and look at AfterimageDifficulty.log there.

**Something seems wrong.**

Set Debug=1 in the ini, play until it happens and report it with
AfterimageDifficulty.log (it lists every hit with its original and its new
damage).

## How it works

Afterimage runs its gameplay rules in Lua scripts. xinput1_3.dll is a proxy of
the Windows controller library: the game loads it at start, it forwards all
controller calls to the real library, finds the game's Lua runtime in memory
and runs AfterimageDifficulty.lua inside it once the game's scripts are
loaded. The script wraps four steps of the game's damage calculation
(PropertyCalculate: normal hits, body contact, percentage hazards and fixed
damage) and multiplies the damage of each hit before the game applies it.
No game code or game file is changed on disk.

The source code can be built with Visual Studio 2022 Build Tools (C++ x64) by
running build.bat; the result is build\xinput1_3.dll.
