# PC game mods by metankus

Ultrawide fixes (21:9 / 32:9), a difficulty mod and performance fixes for PC
games. Each mod has its own repository with the source code, a README with
installation steps and a download on its Releases page.

| Game | Mod | Version | Download |
|---|---|---|---|
| Hyper Light Drifter | [Hyper Light Drifter Ultrawide Fix](https://github.com/metankus/hyper-light-drifter-ultrawide-fix) | 1.2.1 (untested in-game) | [download](https://github.com/metankus/hyper-light-drifter-ultrawide-fix/releases/latest) |
| Death's Gambit: Afterlife | [Death's Gambit: Afterlife Ultrawide Fix](https://github.com/metankus/deaths-gambit-afterlife-ultrawide-fix) | 1.3.2 | [download](https://github.com/metankus/deaths-gambit-afterlife-ultrawide-fix/releases/latest) |
| Aeterna Noctis | [Aeterna Noctis Ultrawide Fix](https://github.com/metankus/aeterna-noctis-ultrawide-fix) | 1.1.0 | [download](https://github.com/metankus/aeterna-noctis-ultrawide-fix/releases/latest) |
| Crypt Custodian | [Crypt Custodian Ultrawide Fix](https://github.com/metankus/crypt-custodian-ultrawide-fix) | 1.1.1 | [download](https://github.com/metankus/crypt-custodian-ultrawide-fix/releases/latest) |
| Crypt Custodian | [Crypt Custodian Enemy Health (Difficulty Mod)](https://github.com/metankus/crypt-custodian-difficulty-mod) | 1.0.0 | [download](https://github.com/metankus/crypt-custodian-difficulty-mod/releases/latest) |
| Afterimage | [Afterimage Difficulty Mod (Damage Multipliers)](https://github.com/metankus/afterimage-difficulty-mod) | 1.0.0 | [download](https://github.com/metankus/afterimage-difficulty-mod/releases/latest) |
| Well Dweller | [Well Dweller Ultrawide Narrow Rooms Fix](https://github.com/metankus/well-dweller-ultrawide-narrow-rooms-fix) | 1.0.0 | [download](https://github.com/metankus/well-dweller-ultrawide-narrow-rooms-fix/releases/latest) |
| Pale Coins | [Pale Coins Ultrawide Fix](https://github.com/metankus/pale-coins-ultrawide-fix) | 1.0.0 | [download](https://github.com/metankus/pale-coins-ultrawide-fix/releases/latest) |
| Fire in the Beastlands | [Fire in the Beastlands Ultrawide Fix](https://github.com/metankus/fire-in-the-beastlands-ultrawide-fix) | 1.0.0 | [download](https://github.com/metankus/fire-in-the-beastlands-ultrawide-fix/releases/latest) |
| Lone Fungus | [Lone Fungus Ultrawide Fix](https://github.com/metankus/lone-fungus-ultrawide-fix) | 1.1.1 | [download](https://github.com/metankus/lone-fungus-ultrawide-fix/releases/latest) |
| Rabi-Ribi | [Rabi-Ribi Ultrawide Fix](https://github.com/metankus/rabi-ribi-ultrawide-fix) | 1.1.0 | [download](https://github.com/metankus/rabi-ribi-ultrawide-fix/releases/latest) |
| Phantom Blade Zero | [Phantom Blade Zero VFX FPS Fix (Emitter Trim)](https://github.com/metankus/phantom-blade-zero-vfx-fps-fix) | experimental | - |
| Elden Ring Nightreign | [Elden Ring Nightreign Performance Fix (Experimental)](https://github.com/metankus/elden-ring-nightreign-performance-fix) | 0.1.1 (experimental, FPS effect not measured) | [download](https://github.com/metankus/elden-ring-nightreign-performance-fix/releases/latest) |
| Elden Ring Nightreign | [Elden Ring Nightreign Disable Vignette](https://github.com/metankus/elden-ring-nightreign-disable-vignette) | 1.0.0 | [download](https://github.com/metankus/elden-ring-nightreign-disable-vignette/releases/latest) |

## How the ultrawide fixes work

They make the game fill a 21:9 screen (e.g. 3440x1440) without stretching: the
camera shows more of the world on the left and right (Hor+), effects cover the
full width, the HUD can sit at the screen edges and menus stay in the centered
16:9 area. They are small proxy DLLs that the game loads by itself; no game
files or saves are changed, and on a 16:9 screen the game looks like the
original.

## Bug reports

Open an issue in the mod's repository with a screenshot, your monitor
resolution, the in-game resolution and the mod's log file from the game folder.
