# TODO for the next DLL version (not built yet)

- `src/main.cpp`, the runtime log lines: SE 1.5.97 is confirmed in game (BlockCode, 20 Dec 2026: `applied: ID 30122 +0x66`,
  node register r15) and VR 1.4.15 too (Lockwoodbr, 19 Dec 2026: `applied: offset 0x4911C0 +0x66`). Change the
  "not tested in game yet" wording to "confirmed in game" for both (the SE line goes through `target.tested`, so mark
  the SE target as tested; the VR line is the `kFixed` branch).
- `src/main.cpp:350`: the "please tell the author (GitHub or Nexus) that it applied on your runtime" line is no longer
  needed for SE 1.5.97 and VR 1.4.15.
- Then a new release (zip + pdb) on GitHub, Nexus 203747 and Dwemer 6814, each on the user's OK.
