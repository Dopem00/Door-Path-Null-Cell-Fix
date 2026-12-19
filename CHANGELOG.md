# Changelog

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
