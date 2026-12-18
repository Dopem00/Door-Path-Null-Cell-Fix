# Changelog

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
