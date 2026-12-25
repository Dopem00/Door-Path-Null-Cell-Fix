# Changelog

## 1.1.1 (24 Dec 2026)

- Fixed: the plugin did not start when the path to your Documents folder has letters that Windows can't write in its
  own language (a Chinese user name on an English PC, for example), or when the log file could not be written.
- No change to the fix itself, its settings or its log lines. If the plugin starts for you now, you notice nothing.

## 1.1.0 (20 Dec 2026)

- Names the door the fix stepped in for. When a null cell is skipped, the log gets one entry per door per game session:
  the door (FormID, base, name, cell, location, position, the plugins that placed it), the linked door on the other
  side (gone, or there with no parent cell, with its plugins), whether the player's quest-marker path ran the search,
  and the stack. The door comes from the search node itself (`+0x20`, the door the node was built from); the hook only
  reads that pointer, the door's FormID and the stack, and the rest runs on the main thread.
- On-screen notice, at most once per door per session: "Door Path Null Cell Fix stopped a crash at <door> (<place>).
  See the log." Optional `DoorPathNullCellFix.ini`, not in the download so a mod manager update never overwrites an
  edit (the README has its text): `bNotify=true` is the default; `false` turns the notice off, the log always writes.
  A missing ini means the defaults.
- `null cell skipped N time(s)` (on new game, load and save) is followed by one `N time(s): door ...` line per door.
- SE 1.5.97 and VR 1.4.15 are confirmed in game (thanks BlockCode and Lockwoodbr): their load lines say so, and the
  "please tell the author" line is gone for them.
- The patch is unchanged: the same call sites, byte checks, scan, Creation Engine Tweaks chaining and cave. The
  notice's game functions are looked up without the lookup that ends the game on a missing ID; a missing one is one
  `notice:` log line.
- Unit tests: the notice IDs and VR offsets (against the VR Address Library's database.csv), a source check that
  `Notice.cpp` uses no Address Library ID lookup, and `tests/settings_test.cpp` for the ini.
- Built with the shared C runtime (`/MD`, the Microsoft Visual C++ Redistributable) instead of building it into the
  DLL. A DLL with the C runtime built in takes fiber local storage (FLS) slots, and Windows 7 and 8 allow only 128 per
  process; when a setup runs out, the game crashes at launch. Needs the latest Visual C++ 2015-2022 Redistributable
  (x64), which most setups already have.

## 1.0.3 (20 Dec 2026)

- VR: fixes the message box "Failed to find the id within the address library: 30122" at SkyrimVR start, which
  ended the game. The two IDs the plugin used on VR (30122 and 18602) are not in the VR Address Library's
  database; they are only in its source table. VR now uses the fixed offsets from that table (`0x4911C0` and
  `0x27A190` from the image base), on VR 1.4.15.0 only. On any other VR version: one log line `not applied: the VR
  offsets are for Skyrim VR 1.4.15.0 only`, nothing patched, never a message box. Thanks to Lockwoodbr for the VR report.
- SE 1.5.97: the IDs are looked up in the Address Library without the call that ends the game on a missing ID. A
  missing ID or a missing Address Library file is now one `not applied: ...` log line instead of a crash.
- AE: unchanged (same lookup, same check at ID 30933 +0x64, same patch).
- All the checks from 1.0.2 stay: the scan for exactly one `mov rcx,[reg+0x18] / call` to the door collector, and the
  chaining after Creation Engine Tweaks.
- Log on VR names the offsets instead of the IDs (`applied: offset 0x4911C0 +0x.. (call offset 0x27A190 ...)`).
- Unit test: fails if any SE or VR address goes through that ID lookup.

## 1.0.2 (19 Dec 2026)

- Works together with Creation Engine Tweaks (`cetweaks.dll`) and its `bPathing_DoorScanCache` option (on by
  default), which replaces the same call (AE ID 30933 +0x64) and loads first. 1.0.1 then found no stock call and
  patched nothing ("not applied (bytes differ)"), so with Creation Engine Tweaks the crash stayed. 1.0.2 sees that the
  call goes into `cetweaks.dll` (also through the jump page it allocates next to the game), keeps that call for every
  cell that is not null and still skips a null cell. Log: `already calls 0x... in cetweaks.dll ... chaining after it`,
  then `applied`.
- Any other plugin's call at that site is left alone: `not applied: ID 30933 +0x64 already calls 0x... in <module>;
  unknown hook, left alone`. 1.0.1 fell back to the scan there and also patched nothing.
- The same check is in the scan used on other AE builds, SE 1.5.97 and VR (Creation Engine Tweaks itself supports
  AE 1.6.1170 and 1.7.104 only).
- Stock games are patched exactly as before (`applied: ID 30933 +0x64`).
- Unit tests for the call check (`tests/site_test.cpp`).

## 1.0.1 (18 Dec 2026)

- Rebuilt from a neutral folder so the debug symbols carry no local paths; no code change.

## 1.0.0

First public release. One DLL for Skyrim AE 1.6.x / 1.7.x, SE 1.5.97 and VR 1.4.15.

- Skips a null cell in the door path search (`TeleportDoorSearch::ExpandNode`, AE ID 30933 +0x64; SE/VR ID 30122),
  the crash at `SkyrimSE.exe+1B4D9F` (`Mutex::Lock`, memory address `0x120`).
- AE: exact byte check at the call. SE / VR: patched only if exactly one `mov rcx,[reg+0x18] / call` to the door
  collector (SE/VR ID 18602) is found; otherwise nothing is written and the bytes are logged.
- A cell that is not null reaches the game's function with all registers and the stack unchanged.
- Log: `DoorPathNullCellFix.log` with the applied line, the first skipped node per session and a running count.
