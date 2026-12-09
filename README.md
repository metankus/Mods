# Mods

Ultrawide fixes, difficulty changers and performance tweaks for PC games.
Each folder holds the full source code of one mod and a README with
installation steps. Ready-to-use downloads are on the
[Releases](https://github.com/Kejczo/Mods/releases) page.

| Game | Mod | Version | Engine | Download |
|---|---|---|---|---|
| Death's Gambit: Afterlife | [Ultrawide Fix](DeathsGambitAfterlife-UltrawideFix) | 1.2.0 | GameMaker (x86) | [zip](https://github.com/Kejczo/Mods/releases/tag/DeathsGambitAfterlife-UltrawideFix-v1.2.0) |
| Aeterna Noctis | [Ultrawide Fix](AeternaNoctis-UltrawideFix) | 1.0.1 | Unity (Mono) | [zip](https://github.com/Kejczo/Mods/releases/tag/AeternaNoctis-UltrawideFix-v1.0.1) |
| Crypt Custodian | [Ultrawide Fix](CryptCustodian-UltrawideFix) | 1.0.0 | GameMaker (x64) | [zip](https://github.com/Kejczo/Mods/releases/tag/CryptCustodian-UltrawideFix-v1.0.0) |
| Hyper Light Drifter | [Ultrawide Fix](HyperLightDrifter-UltrawideFix) | 1.0.0 | GameMaker (x64) | [zip](https://github.com/Kejczo/Mods/releases/tag/HyperLightDrifter-UltrawideFix-v1.0.0) |
| Afterimage | [Difficulty Multipliers](Afterimage-DifficultyMultipliers) | 1.0.0 | Unreal Engine 4 | [zip](https://github.com/Kejczo/Mods/releases/tag/Afterimage-DifficultyMultipliers-v1.0.0) |
| Well Dweller | [Narrow Rooms](WellDweller-NarrowRooms) (add-on for the SUWSF ultrawide fix) | 1.0.0 | GameMaker (x64) | [zip](https://github.com/Kejczo/Mods/releases/tag/WellDweller-NarrowRooms-v1.0.0) |
| Pale Coins | [Ultrawide Fix](PaleCoins-UltrawideFix) | work in progress | GameMaker (x64) | - |
| Phantom Blade Zero | [Emitter Trim](PhantomBladeZero-EmitterTrim) (UE4SS Lua, performance) | experimental | Unreal Engine 5 | - |

## Installing

Download the zip from the mod's release, extract it into the game folder (in
Steam: right-click the game > Manage > Browse local files) and read the mod's
README for the in-game settings. The mods do not change game files or saves;
to uninstall, delete the files you copied.

Most mods are a proxy DLL (`version.dll` / `xinput1_3.dll`) that the game
loads on start. Do not combine two mods that use the same DLL name. Some
antivirus programs flag proxy DLLs by heuristics; the source code is here.

## Building

Each mod has a `build.bat` for Visual Studio 2022 Build Tools (C++ desktop
workload; the Unity mod also uses the bundled C# compiler). Run it from the
mod's folder; the output goes to `build\`.

## Bug reports

Open an issue with a screenshot, your monitor resolution, the in-game
resolution and the mod's log file from the game folder.

## License

[MIT](LICENSE). The mods contain no game files or assets.
