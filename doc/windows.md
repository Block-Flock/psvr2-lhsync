# PS VR2 with base stations on Windows

Lines your base stations, Index controllers and trackers up with a PS VR2 in SteamVR, using only the headset's cameras. No
tracker on the headset, no Space Calibrator.

**It is new.** It works on the one real setup it has been used on so far, with two 1.0 base stations and PSVR2 Toolkit. Yours may
be different, so tell us how it goes, and send the logs if something is off.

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
2. Download `psvr2-lhsync-windows.zip` from the [latest release](https://github.com/Block-Flock/psvr2-lhsync/releases/latest),
   right-click it and choose **Extract All**.
3. Double-click **PSVR2 LHsync** in the new folder, and press **Install** in the window. The files aren't signed, so Windows may
   ask if you trust them. If you'd rather not, stop here. It also turns on SteamVR's setting `activateMultipleDrivers`, which lets
   more than one driver run.
4. Turn on the headset and start SteamVR.

From then on **PSVR2 LHsync** is in your Start menu, and you can delete the folder. To update, do the same with the new download.
The button says **Update** then.

## Use

1. Turn on the base stations and your controllers or trackers.
2. Open **PSVR2 LHsync** from the Start menu. The window shows what works already, and turns green once everything is lined up.
   You can leave it open and look at it from VR with SteamVR's desktop view.
3. If **Camera calibration known** doesn't get its check mark, turn the headset off and on once while SteamVR keeps running.
4. Put the headset on and look around slowly, at every base station, for two or three minutes. When it works, your controllers
   jump to where your hands are. With only two base stations it can take longer, and moving your hands helps to tell them apart.
5. If **Headset's cameras report lights** doesn't get its check mark, turn on the Sense controllers, wait a minute, and look again. Please tell
   us if that changed anything. It has only been used with them on, so we don't know yet if it works without.
6. If it aligned: play a bit, and see if your hands stay in the right place.
7. If your hands are off and stay off, or it doesn't line up for minutes, press **Realign** in the window. It forgets what
   it knew about your headset and room, and finds it again. Your hands stay where they are until then.

## Send us the logs

If something doesn't work, the logs help us find out why. A session of five to ten minutes is enough, and keeps the file small.

1. **Close SteamVR.** The logs aren't complete before that.
2. Open **PSVR2 LHsync** and press **Save logs**. It puts a file like `psvr2-lhsync-logs-20270101-201500.zip` on your desktop. It
   doesn't send anything by itself.
3. Send that zip **privately** to BellTower, for example in a Discord message. If it is too big for that, use a
   file sharing link. Please don't attach it to a GitHub issue, as anyone can read those.
4. Add a few lines:

   ```
   Did it align, and after how long:
   Which lines in the window had no check mark:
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
- **The window stays at "Ready for SteamVR", or your controllers don't show up at all.** Close SteamVR,
  open the downloaded folder again and install once more, then start SteamVR.
- **It aligned, but wrong.** Look around at all base stations for another minute, then try **Realign**. After that, collect the logs either way.
- **You want everything back as it was.** Close SteamVR, open **PSVR2 LHsync** and press **Uninstall**. One SteamVR setting stays on,
  `activateMultipleDrivers`, which Space Calibrator uses as well. The logs stay in `%LOCALAPPDATA%\psvr2-lhsync` until you delete
  that folder.

## Known limits

- It has been used on one real setup so far. The rest was tested with stand-ins for SteamVR and the headset.
- 2.0 base stations have only been tried in simulation, on Linux too.
- Nothing here helps with Sense controllers. They keep working as Sony's driver has them.
- Every session is recorded for now, 150 MB at most, and the three newest are kept.
  To turn that off, set `"record": false` in
  `%LOCALAPPDATA%\Programs\psvr2-lhsync\psvr2_lhsync\resources\settings\default.vrsettings`.
