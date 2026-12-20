# TODO for the next DLL version (not built yet)

- `src/main.cpp`, the runtime log lines: SE 1.5.97 is confirmed in game (BlockCode, 20 Dec 2026: `applied: ID 30122 +0x66`,
  node register r15) and VR 1.4.15 too (Lockwoodbr, 19 Dec 2026: `applied: offset 0x4911C0 +0x66`). Change the
  "not tested in game yet" wording to "confirmed in game" for both (the SE line goes through `target.tested`, so mark
  the SE target as tested; the VR line is the `kFixed` branch).
- `src/main.cpp:350`: the "please tell the author (GitHub or Nexus) that it applied on your runtime" line is no longer
  needed for SE 1.5.97 and VR 1.4.15.
- Then a new release (zip + pdb) on GitHub, Nexus 203747 and Dwemer 6814, each on the user's OK.

## Done in 1.1.0 (20 Dec 2026, not released yet)

- Both lines above are done: kSE and kVR are marked tested, the SE and VR load lines say "confirmed in game on 1.5.97" /
  "on 1.4.15", and the "please tell the author" line no longer prints on any shipped runtime (all three are tested).
- Left: the release (zip + pdb) on GitHub, Nexus 203747 and Dwemer 6814, each on the user's OK.

## 1.1.0 round 2 (20 Dec 2026, not released yet)

- The ini is no longer in the main zip (a mod manager update would overwrite a player's `bNotify=false`); the DLL
  uses the defaults without it, and the README carries its text. The repo keeps `DoorPathNullCellFix.ini` as the sample.
- `BuildPlayerMarkerPath`'s length (0x130) is measured on AE only; on SE/VR only the "searched by" label could be off.
  If an SE or VR log ever shows the marker path in the stack but "not the player's quest-marker path", measure it there.
