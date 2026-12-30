# Windows test build

Lines your base stations, Index controllers and trackers up with a PS VR2 in SteamVR, using only the headset's cameras. No
tracker on the headset, no Space Calibrator.

**This is a test build.** A tester has run the first two with a real PS VR2. They read everything they need from the headset, but
didn't align properly: the first got the length of the base stations' flashes wrong, and the second took 1.0 stations for 2.0 ones
with OpenHouse. Both are fixed in `windows-test-3`, which aligns when it is fed that tester's recordings. **Nobody has seen it
align in a real headset on Windows yet**, so your logs help a lot.

It adds a small driver to SteamVR that listens to what Sony's driver gets from the headset. It doesn't change any of Sony's
files, and sends nothing to the headset. To listen, it hooks into Sony's driver in memory while SteamVR runs.

## You need

- A PS VR2 with the PC adapter, and the [PlayStation VR2 App](https://store.steampowered.com/app/2580190/) from Steam. It
  should work in SteamVR as usual before you start.
- Two or more base stations, and lighthouse controllers or trackers with their dongles.
- Optional: [PSVR2 Toolkit](https://github.com/BnuuySolutions/PSVR2Toolkit). It should work with or without, and we want to
  hear about both.
- Optional: [OpenHouse](https://github.com/YusufOzmen01/openhouse/releases/latest) instead of SteamVR's own lighthouse driver.
  Its Windows download needs a processor with AVX2. If you can, test once without it and once with it.

## Install

1. Turn off Space Calibrator, SpaceSync and anything else that moves devices: SteamVR > Settings > Startup / Shutdown >
   Manage Add-ons. Then close SteamVR.
2. Download `psvr2-lhsync-windows.zip` from the [releases](https://github.com/Block-Flock/psvr2-lhsync/releases) and unpack all
   of it.
3. Double-click `install.bat`. The files aren't signed, so Windows may ask if you trust them. If you'd rather not, stop here.
   It also turns on SteamVR's setting `activateMultipleDrivers`, which lets more than one driver run.
4. Turn on the headset and start SteamVR.

## Test

1. Turn on the base stations and your controllers or trackers.
2. With SteamVR running, open `status.bat`. It has a list like this, and each line turns to `[ok]` when it works:

   ```
   [ok]   Sony's driver found: ...
   [ok]   Headset sends its motion
   [ok]   Headset tracks itself
   [..]   Headset's cameras report lights
   [ok]   Camera calibration known
   ...
   [..]   Aligned (look around the room, at every base station)
   ```

3. If **Camera calibration known** stays at `[..]`, turn the headset off and on once while SteamVR keeps running.
4. Put the headset on and look around slowly, at every base station, for two or three minutes. When it works, your controllers
   jump to where your hands are. With only two base stations it can take longer, and moving your hands helps to tell them apart.
5. If **Headset's cameras report lights** stays at `[..]`, turn on the Sense controllers, wait a minute, and look again. Please tell
   us if that changed anything. The first tester had them on, so we don't know yet if it works without.
6. If it aligned: play a bit, and see if your hands stay in the right place.

Play for five to ten minutes at most before you collect the logs, so that the file stays small.

## Send us the logs

1. **Close SteamVR.** The logs aren't complete before that.
2. Double-click `collect-logs.bat`. It puts a file like `psvr2-lhsync-logs-20270101-201500.zip` on your desktop. It doesn't send
   anything by itself.
3. Send that zip **privately** to whoever asked you to test, for example in a Discord message. If it is too big for that, use a
   file sharing link. Please don't attach it to a GitHub issue, as anyone can read those.
4. Add a few lines:

   ```
   Did it align, and after how long:
   Which lines in status.bat were not [ok]:
   Were your hands in the right place (about how far off):
   Base stations: how many, 1.0 or 2.0:
   Controllers / trackers:
   OpenHouse: yes / no        PSVR2 Toolkit: yes / no, version:
   Sense controllers on: yes / no
   Anything odd (crashes, stutter, headset tracking worse than usual):
   ```

Do it even if nothing worked, or if SteamVR crashed.

### What is in the zip

| File | What it has |
|---|---|
| `psvr2-lhsync.log`, `status.txt` | What the add-on did |
| `recording-*.txt` | How your head and devices moved, and where the cameras saw bright spots. **No camera pictures, no sound** |
| `steamvr-*.txt` | How your head moved, as SteamVR has it |
| `state` | Your headset's camera calibration, and what was learned about the room |
| `vrserver*.txt` | SteamVR's own log. It lists your devices, and can have your headset's serial number and names of VR apps |
| `system.txt` | Windows, processor, graphics card, SteamVR version and its drivers |

Your user name, computer name, Steam ID and the serial numbers of controllers and trackers (`LHR-...`) are replaced. Those of the
base stations stay, as they are needed. You can open the zip and look before you send it. The two newest sessions are in it.

## If something goes wrong

- **The add-on doesn't start, or SteamVR says a driver was blocked.** After a crash SteamVR turns add-ons off. Collect the logs
  first, then turn `psvr2_lhsync` back on under Manage Add-ons.
- **`status.bat` says "Nothing yet", or your controllers don't show up at all.** Close SteamVR, run `install.bat` again and look at
  what it says, then start SteamVR once more.
- **It aligned, but wrong.** Look around at all base stations for another minute. Then collect the logs either way.
- **You want everything back as it was.** Close SteamVR and double-click `uninstall.bat`. One SteamVR setting stays on,
  `activateMultipleDrivers`, which Space Calibrator uses as well. The logs stay in `%LOCALAPPDATA%\psvr2-lhsync` until you delete
  that folder.

## Known limits

- The current build was only tested with stand-ins for SteamVR and the headset, and with one tester's recordings.
- 2.0 base stations have only been tried in simulation, on Linux too.
- Nothing here helps with Sense controllers. They keep working as Sony's driver has them.
- Every session is recorded for now, 150 MB at most, and the three newest are kept.
  To turn that off, set `"record": false` in
  `%LOCALAPPDATA%\Programs\psvr2-lhsync\psvr2_lhsync\resources\settings\default.vrsettings`.
