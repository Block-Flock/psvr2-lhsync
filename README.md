# psvr2-lhsync

Lines SteamVR base stations up with a PS VR2, using only the headset's own cameras. They see the stations flash, and the timing
says which station is which. No tracker on your head, no manual calibration, and it keeps correcting while you play.

**Want to play? Get [psvr2-ohls](https://github.com/Block-Flock/psvr2-ohls).** That is the whole driver for Linux, with this,
OpenHouse and SlimeVR support built in, and one link to paste into Envision.

**On Windows with SteamVR? [Download the add-on](https://github.com/Block-Flock/psvr2-lhsync/releases/latest)** and follow the
[guide](doc/windows.md). It sits next to Sony's driver.

The rest of this repo is only the part that works out the alignment, for people who want to read it, test it or use it in another driver. That
part doesn't talk to USB, to a headset or to a lighthouse driver by itself.

## Build and test

```sh
cmake -S . -B build && cmake --build build -j4
ctest --test-dir build --output-on-failure
```

It needs a C++20 compiler and CMake, on Linux or on Windows with MinGW-w64. The tests simulate rooms with two to four stations, lamps, blinking lights,
reflections, drift, jumps and restarts. No headset needed.

To replay a recording made with `PSVR2_LIGHTHOUSE_SYNC_RECORD=<folder>` in psvr2-ohls:

```sh
SIM_VERBOSE=1 REPLAY=recording.txt build/lhsync-tests "[replay]"
```

## Use it in a driver

Link `psvr2-lhsync` and include [`psvr2/psvr2_lighthouse_sync.h`](src/psvr2/psvr2_lighthouse_sync.h). It is a C interface, and can
be called from any thread:

1. `psvr2_lighthouse_sync_create`, with a folder where it can keep what it learns.
2. `_set_calibration` with the headset's camera calibration block, and `_push_clock` with the difference between the host's clock
   and the headset's.
3. `_push_head_pose` and `_push_ld` with every head pose, and every packet of the cameras' LED detector.
4. `_set_station` and `_push_device` with where the lighthouse driver says the stations and devices are.
5. `_get_alignment` gives the pose of the lighthouse space in the headset's, once it is known.

[`psvr2.c`](https://github.com/Block-Flock/psvr2-ohls/blob/main/src/xrt/drivers/psvr2/psvr2.c) and
[`target_builder_psvr2.c`](https://github.com/Block-Flock/psvr2-ohls/blob/main/src/xrt/targets/common/target_builder_psvr2.c) show
how psvr2-ohls does that. The packet layouts are the PS VR2's, but the method should fit any headset whose cameras report
bright spots at a steady rate. Inside of Monado, build with `-DLHSYNC_LOG=OFF`.

## How it works

- The headset finds bright spots in its four cameras by itself, and the driver reads those.
- The cameras' LED detector runs at 59.94 Hz, and 1.0 stations flash at 120 Hz. So each station's flash drifts through the
  exposures, and is seen for about 1.1 seconds every 8.57 seconds. Lamps stay, and are ignored.
- Stations flash a fraction of a millisecond apart, which puts them a quarter to half a second apart in that rhythm. This names
  the station. Nothing has to be guessed from the shape of the room.
- Reflections come at the right time from the wrong direction. The dimmer of two is dropped, and flashes that don't fit are left
  out.
- [`psvr2_lighthouse_timing.hpp`](src/psvr2/psvr2_lighthouse_timing.hpp) solves the turn and position from the named flashes, then
  follows them with a filter, as the headset's own space drifts. While locked it solves again from scratch every 15 seconds,
  and switches if another answer is clearly better.
- It also measures how the cameras really sit in this headset, and keeps that per headset.
- [`psvr2_lighthouse_aligner.hpp`](src/psvr2/psvr2_lighthouse_aligner.hpp) takes jumps of the headset's space along at once, and
  slips small corrections in slowly.
- 2.0 stations have no such flash. They use the older solver in [`third_party/questlhsync`](third_party/questlhsync).

## How well it works

The same 28 recorded sessions, played through the old method and the new one:

| | Old | New |
|---|---|---|
| Sessions that ever aligned | 20 | 28 |
| Median time to first alignment | 168 s | 41 s |
| Aligned within a minute | 0 | 19 |
| Average share of a session spent aligned | 46 % | 84 % |
| Median miss, measured at the base stations | 3.8 cm | 0.9 cm |

17 of the 28 sessions were never used for tuning. All are from one room and one headset, with three 1.0 stations. The times only
count sessions that aligned, and the miss is from the 19 sessions where both methods could be scored. The old method ran
without the optional switches that were in daily use, three long sessions were left out because the old method's runs weren't
finished, and five more had no usable flashes or station positions.

Known limits:

- 2.0 stations, 1.0 stations with stock firmware, and four stations were only tried in simulation.
- While you sit still with two stations at eye level, devices can be 15 to 35 cm off until you move your head.
- A few cold starts locked on more than 40 cm off in replays: about 1 in 240 with three stations, 6 in 430 with two. It keeps
  checking itself, and should correct that.

## What is where

| | |
|---|---|
| `src/psvr2` | The sync |
| `include` | The few Monado headers that it uses |
| `third_party/questlhsync` | The solver from QuestLHSync, with changes |
| `windows` | The SteamVR add-on for Windows, its scripts and its tests |
| `third_party/minhook`, `third_party/openvr` | What the add-on needs |
| `tests` | Simulated rooms, and the replay |
| `tools/update-from-ohls.sh` | Copies the code from psvr2-ohls, where it is developed. Send changes there |

This repo used to have the whole driver in it. That is [psvr2-ohls](https://github.com/Block-Flock/psvr2-ohls) now.

## Credits and licences

- The idea, and the solver for 2.0 stations: [QuestLHSync](https://github.com/CreoleVR/QuestLHSync) by CreoleVR and
  [YusufOzmen01's fork](https://github.com/YusufOzmen01/QuestLHSync), MIT.
- How the Windows add-on moves devices also comes from QuestLHSync. It uses [MinHook](https://github.com/TsudaKageyu/minhook)
  (BSD-2) and the [OpenVR](https://github.com/ValveSoftware/openvr) header (BSD-3).
- [Monado](https://gitlab.freedesktop.org/monado/monado) for the headers, BSL-1.0. [Catch2](https://github.com/catchorg/Catch2)
  for the tests, BSL-1.0.
- Everything else is BSL-1.0, and was largely written with Claude. Not affiliated with Sony or Valve.
