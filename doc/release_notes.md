**New since v1.0.0**
- Fixed: once it had worked well for a while, it could refuse to line up in later sessions, for good.
- One window for everything instead of a bunch of `.bat` files: install, see how it is going, save logs, uninstall. It is in the Start menu once installed.
- A **Realign** button, which forgets the alignment and finds it again.

If you have an older version, close SteamVR, open this one and press **Update** or **Install**.

---

Use Index controllers, Vive trackers and other lighthouse devices with a PS VR2 in SteamVR on Windows, lined up by the headset's own cameras. No tracker on the headset, no Space Calibrator.

**Install:** close SteamVR, download `psvr2-lhsync-windows.zip` below, right-click it and choose **Extract All**. Double-click **PSVR2 LHsync** in the new folder and press **Install**. Then start SteamVR and look around at your base stations. The [guide](https://github.com/Block-Flock/psvr2-lhsync/blob/main/doc/windows.md) has the details.

**On Linux?** Use [psvr2-ohls](https://github.com/Block-Flock/psvr2-ohls), which has this built in.

**What it does**
- Works next to Sony's driver, and changes none of its files.
- Lines up by itself, usually within a few minutes, and keeps correcting while you play.
- Keeps working as before: the PS VR2's Sense controllers, with their buttons.

**Good to know**
- It is new. On Windows it has been used on one real setup so far, with two 1.0 base stations and PSVR2 Toolkit.
- 2.0 base stations have only been tried in simulation.
- We don't know yet if it works with the Sense controllers turned off. If it doesn't line up, turn them on.
- The files aren't signed, so Windows may ask if you trust them.
- It keeps recordings of the last three sessions on your PC, 150 MB each at most: how your head and devices moved, and where the cameras saw bright spots. No pictures or sound, and nothing is sent anywhere. The guide says how to turn that off.

Something wrong? Press **Save logs** in the window. It makes a zip that helps us find out why. Send it privately, not in a GitHub issue.
