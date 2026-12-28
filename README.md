# Yerevan Drift

Drive and drift through a detailed Yerevan. Unreal Engine 5.9, Windows.

## Open the project

1. Install Unreal Engine 5.9, [Git LFS](https://git-lfs.com) and Visual Studio 2022 with "Game development with C++".
2. `git lfs install`, then clone this repository (about 5 GB).
3. Epic's own files are not in here, they may not be published: make an empty project from Unreal's Vehicle template and copy its folders `Content/VehicleTemplate`, `Content/Vehicles` and `Content/Input` into this project's `Content`.
4. Open `YerevanDrift.uproject` and answer Yes when it asks to build the plugin.
5. The city is the level `Content/Yerevan/Lvl_Yerevan`.

## What is where

| Folder | Contents |
|---|---|
| `Plugins/YerevanTraffic/Source/YerevanTraffic` | tyres, traffic, crashes and explosions, menus, map, driver's view |
| `Plugins/YerevanTraffic/Source/YerevanLoading` | loading screen |
| `Content/Yerevan` | the city |
| `Content/Cars`, `Content/S15` | cars to drive |
| `Content/UI` | logo, letters, places shown on the map |

## Keys

| Key | |
|---|---|
| W / S, A / D | gas and brake, steer |
| Space | hand brake |
| Tab | camera, also the driver's view |
| M | map: search, route, teleport |
| R | back to the road |
| N | change the weather |
| B | let the day run, or stop it |
| H | horn |
| Backspace | put the car back on its wheels |
| Esc | menu |

Spectator mode (main menu or Esc): fly over the city with W A S D and the mouse, E / Q up and down, Shift faster, mouse wheel for the speed, R back to the car.

## Licences

Models, sounds and map data come from other people: see [CREDITS.md](CREDITS.md). Some of the car models may not be used commercially.
