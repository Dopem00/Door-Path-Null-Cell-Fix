# Door Path Null Cell Fix

![Door Path Null Cell Fix](docs/banner.png)

A small SKSE plugin for Skyrim Special Edition (Anniversary Edition 1.6.x / 1.7.x, and SE 1.5.97) and Skyrim VR 1.4.15,
one DLL for all of them. It fixes a crash to desktop in the game's door path search: the search that draws the quest
marker path on your compass and map, and that NPCs use to plan long trips through doors. The crash happens when a door
on the way leads to a cell that does not exist in the running game.

**Download:** [Nexus Mods](https://www.nexusmods.com/skyrimspecialedition/mods/203747) · [GitHub releases](https://github.com/Dopem00/Door-Path-Null-Cell-Fix/releases)

**Also available in one file:** [Dopem's Fixes - All in One](https://github.com/Dopem00/Dopems-Fixes) ([Nexus Mods](https://www.nexusmods.com/skyrimspecialedition/mods/204402)) has this same fix together with FaceMorphLock Fix, Papyrus Long String Fix and NPC Height and Weight Fix, with one switch per fix. If you want only this fix, stay here. You do not need both.

**1.0.1:** rebuilt from a neutral folder so the debug symbols carry no local paths; no code change.

**1.0.2:** works together with Creation Engine Tweaks' `bPathing_DoorScanCache` (see "Creation Engine Tweaks" below).

**1.0.3:** VR no longer stops at start with "Failed to find the id within the address library: 30122". VR 1.4.15 now uses
fixed offsets, not the VR Address Library (see "Runtime coverage"). On SE, a missing Address Library ID or file is one
`not applied` log line instead of a crash. AE unchanged.

**1.1.0:** names the door it stepped in for, in the log and in an on-screen notice: "Door Path Null Cell Fix stopped a
crash at <door> (<place>). See the log." (see "Which door?" below; the notice can be turned off in an optional
`DoorPathNullCellFix.ini`, which you make yourself: see "Settings" under "Install"). The patch itself is the same as 1.0.3. SE 1.5.97 and VR 1.4.15 were confirmed in game with 1.0.3.

**1.1.1:** starts whatever letters the path to your Documents folder has, and when the log file cannot be written. The fix
itself is the same as 1.1.0.

## The bug in plain words

To find a path that goes through doors (out of a house, through a city gate, down a trapdoor), the game searches from
door to door. For each place it reaches, it looks at the doors in that cell and adds "the other side of each door" as
the next place to look at. When the other side is an interior, the next place is simply the cell that the linked door
stands in.

The game never checks whether that cell is really there. If a door's partner has no cell at runtime (a door from a
mod that was changed or removed, a persistent door whose cell is missing in your save, a broken door link), the search
adds a place with no cell. A moment later it tries to lock that cell's door list, reads address `0x120` (an offset
from a null pointer), and the game crashes.

It tends to happen at the same spot every time: when you leave a building, when a quest marker updates, when you open
the map, or when an NPC near you starts a long trip.

This plugin adds the missing check. A place with no cell gets no doors, so the search treats it as a dead end and goes
on with the other routes, exactly as if that door led nowhere. Every other cell goes through the game's own code
unchanged.

## How to recognise the crash

Crash Logger SSE AE VR shows on 1.7.104 (other plugins' frames left out):

```
Unhandled exception "EXCEPTION_ACCESS_VIOLATION" at 0x7FF... SkyrimSE.exe+01B4D9F	cmp [rdi], eax |  Mutex::Lock1_140132BD0_1B4D9F)
Access Violation: Tried to read memory at 0x000000000120
	Base Register: rdi = 0x0000000000000120 (likely invalid)

CALL STACK ([P]robable / [S]tack scan):
	[ 0][P] SkyrimSE.exe+01B4D9F	Mutex::Lock1_140132BD0_1B4D9F -> 13663+0x1F
	[ 1][P] SkyrimSE.exe+02C30C2	FUN_1402c3060_2C30C2 -> 19071+0x62
	[ 3][P] SkyrimSE.exe+04E4D59	TeleportDoorSearch::ExpandNode_4E4D59 -> 30933+0x69
	[ 4][P] SkyrimSE.exe+04E64CA	TeleportDoorSearch::Step_4E64CA -> 30964+0x6A
	[ 5][P] SkyrimSE.exe+04E4C48	TeleportDoorSearch::Run_4E4C48 -> 30932+0x398
	[ 6][P] SkyrimSE.exe+04D9F85	Pathing::FindDoorsOnPath_4D9F85 -> 30658+0x355
	[ 7][P] SkyrimSE.exe+074B7FD	PlayerCharacter::BuildPlayerMarkerPath_74B7FD -> 40517+0xDD
	...
	[11][P] SkyrimSE.exe+09347B4	HUDMenu::ProcessMessage_9347B4 -> 51612+0x1634
```

The key signature is `Mutex::Lock <- TeleportDoorSearch::ExpandNode <- FindDoorsOnPath <- BuildPlayerMarkerPath`
with a read of memory address `0x120`. When an NPC's travel package runs the search, the frames below `FindDoorsOnPath` are
AI and package frames instead of the HUD. On SE 1.5.97 and VR the offsets differ, the names are the same.

## Technical write-up

Address Library IDs are AE IDs (shared by 1.6.x and 1.7.x). The SE 1.5.97 IDs and the VR 1.4.15 offsets are in the
table under "Runtime coverage".

| ID | What it is |
|---|---|
| 30933 | `TeleportDoorSearch::ExpandNode`: expands one node of the door search |
| 19071 | Locks a cell (`cell+0x120`) and collects its teleport doors into the search's door array |
| 13663 | The spin lock that crashes on the null cell |

A search node is `{ +0x08 bool exterior, +0x10 TESWorldSpace*, +0x18 TESObjectCELL* }`. Inside 30933 (offsets from the
1.7.104 build):

```
+0x30  mov r13,rdx              ; r13 = the node
+0x39  lea rbx,[rcx+0x1C0]      ; rbx = the search's door array
+0x48  mov [rbx+0x10],r15d      ; door array size = 0
+0x4C  cmp byte [rdx+0x8],r15b  ; exterior? -> +0x55, the worldspace path (null-safe)
+0x60  mov rcx,[r13+0x18]       ; node->cell, can be null
+0x64  call 19071               ; locks cell->lock at cell+0x120   <-- the crash
+0x69  ...                      ; rax is not used after the call
```

Child nodes are built from the linked door of each teleport door: with no worldspace, the child's cell is the linked
door's parent cell, with no null check.

## The fix

The plugin points that one `call` at `+0x64` to a small piece of code in the SKSE trampoline:

```
test rcx, rcx
jz   null
mov  rax, 19071
jmp  rax                  ; a real cell: the game's own call, registers and stack untouched
null:
mov  rcx, <node register>
mov  rax, OnNullCell
jmp  rax                  ; count it, log the first one, name the door (1.1.0), return 0
```

A cell that is not null reaches 19071 exactly as before (the return address on the stack is the game's own). A null
cell returns at once. The door array was already emptied at `+0x48`, so the node simply has no children and the
search goes on.

### Which door? (1.1.0)

Each child node is built from one teleport door `D` of its parent's cell (1.7.104 offsets in ExpandNode):

```
+0x0A6 mov rsi,[rcx+rax*8]   ; D, from the door array that 19071 fills
+0x3A3 call ...              ; D's ExtraTeleport: the linked door's handle (L)
+0x3AB call ...              ; L's handle -> LookupReferenceByHandle -> L->parentCell, or null when no reference
+0x3B0 mov [rbx+0x18],rax    ; the child's cell
+0x3BB mov [rbx+0x20],rsi    ; the child's door: D
+0x3CA ...                   ; +0x28..+0x30: L's position
```

So the node with the null cell names, at `+0x20`, the door `D` whose other side has no cell: either `L` does not exist
any more (its handle names no reference), or `L` has no parent cell. The cave is unchanged: its null branch already
passes the node to `OnNullCell`. There, on the search's thread, the plugin reads only the door pointer, its FormID and
form type and `L`'s position, under an exception guard, plus the return addresses on the stack. Everything else is done
on the main thread (an SKSE task): it looks the door up again by FormID and logs:

- the door: FormID, base object and name, its cell (interior or exterior, with the worldspace), its location, position,
  and the plugins that placed or edited it;
- the linked door: whether its handle still names a reference; if so its FormID, base, flags (deleted, disabled), its
  cell ("no parent cell" is the null cell), its persistent cell and its plugins;
- who searched: "the player's quest-marker path" when `PlayerCharacter::BuildPlayerMarkerPath` is on the stack, else
  "not the player's quest-marker path" (an NPC's trip or another path search), whether it ran on the main thread, and
  the first 12 return addresses as `module+offset`. The search object itself holds no actor, so an NPC is not named.
  The length of `BuildPlayerMarkerPath` used for this check is measured on AE 1.7.104; on SE and VR a different length
  could only make this label wrong, never anything else, and the stack below it shows the truth.

Each door is reported and shown once per game session; every later time is counted. All null-cell children of one
search share one node (the search keys nodes by their cell), so when several doors lead to "no cell", the one named is
the door of the cheapest route; a later search may name another.

The game functions this uses are looked up like the fix's own, never through a lookup that ends the game on a missing
ID (`tests/site_test.cpp` checks the source): AE IDs 14617 / 12332 / 52933 / 19812 / 40517, SE IDs 14461 / 12204 / 52050
/ 19385 / 39441, VR fixed offsets `0x1A3F60` / `0x143180` / `0x908170` / `0x2AABF0` / `0x6C4D30` (the VR Address Library's
`database.csv` rows for those SE IDs). They are `TESForm::LookupFormByID`, `LookupReferenceByHandle`, the game's
notification function, `TESObjectREFR::GetCurrentLocation` and `PlayerCharacter::BuildPlayerMarkerPath` (only compared
with the stack). A missing one is one `notice: ...` log line and drops only that detail; the fix stays on.

### Safety

Before writing anything, the plugin checks:

- on AE, the exact bytes `49 8B 4D 18 E8` (`mov rcx,[r13+0x18] / call`) at `+0x60`, with the call going to ID 19071
  (resolved through the Address Library);
- otherwise (another AE build, SE, VR) it scans the first `0x100` bytes of the function for
  `mov rcx,[reg+0x18] / call 19071` and needs **exactly one** match;
- if that call already goes into Creation Engine Tweaks (`cetweaks.dll`), it chains to it (next section); if it goes
  anywhere else, it patches nothing.

If the check fails, it logs `not applied (bytes differ)`, patches nothing, and writes the function's first bytes to its
log. The final write is checked against the bytes it read just before. The plugin writes nothing into saves.

### Runtime coverage

| Runtime | Status |
|---|---|
| 1.7.104 | Verified: the bytes were checked against the game's code, and the fix was tested in game (after four crashes with this signature in one night, the same step out of the building runs with no crash, and the log shows the null cell caught) |
| Other AE builds (1.6.x, other 1.7.x) | Byte-check guarded: patched only on the exact call, otherwise "not applied" |
| SE 1.5.97 | Confirmed in game by BlockCode (20 Dec): 1.0.3 logged `applied: ID 30122 +0x66` (node register r15) and the code matched the expected pattern. Patched only if the scan finds exactly one `mov rcx,[reg+0x18] / call 18602`; otherwise it logs "not applied" plus the function's bytes. A missing ID or Address Library file is one "not applied" line (1.0.3) |
| VR 1.4.15 | Tested in game by a player: 1.0.3 logged `applied: offset 0x4911C0 +0x66` (node register r15) and the code matched the expected pattern, on a list of about 1,950 plugins (thanks, Lockwoodbr). Fixed offsets on VR 1.4.15.0 only (1.0.3), then the same scan as SE; any other VR version: one "not applied" line, nothing patched |

| | AE | SE 1.5.97 | VR 1.4.15 (fixed offsets, since 1.0.3) |
|---|---|---|---|
| ExpandNode | 30933 | 30122 (`0x140481220`) | offset `0x4911C0` (`0x1404911C0`, SE 30122) |
| collect a cell's doors | 19071 | 18602 (`0x140268BC0`) | offset `0x27A190` (`0x14027A190`, SE 18602) |

Sources, all in [alandtse/skyrim_vr_address_library](https://github.com/alandtse/skyrim_vr_address_library):
meh321's SE-to-AE address match (`se-ae-attempted-match.csv`) maps SE `0x140268BC0` to AE 1.6.318 `0x14027B980`
(ID 19071). ExpandNode has no direct row there, but its neighbour AE 30934 is SE 30123 (`se_ae.csv`,
`TeleportDoorSearch::Func2`), and the public 1.5.97 names (`1.5.97_comments.csv`) call SE `0x140481220`
`TeleportDoorSearch::Func1`. The VR addresses come from `addrlib.csv` (and `sse_vr.csv`), the source tables of the
VR Address Library. The `database.csv` the VR Address Library ships does not carry IDs 30122 and 18602, so 1.0.0 to
1.0.2, which looked them up there, stopped SkyrimVR at start with "Failed to find the id within the address library:
30122". Since 1.0.3 VR uses the two addresses as fixed offsets from the image base, on VR 1.4.15.0 only (VR has one
build); the VR Address Library is not used. The SE code bytes were read from the 1.5.97 exe (the scan finds the one
call at +0x66, node register r15); the VR code bytes have since been seen in a player's log and matched the same way (tested in game on VR 1.4.15 by Lockwoodbr, 19 Dec 2026: `applied: offset 0x4911C0 +0x66`, node register r15), and the SE code was confirmed in game on 1.5.97 by BlockCode (20 Dec 2026: `applied: ID 30122 +0x66`, node register r15). That is why the plugin demands exactly one matching call and, on a mismatch,
writes the bytes to its log.

If your log says `not applied` on any runtime, please send us your `DoorPathNullCellFix.log` (GitHub issue or Nexus
comment).

### Creation Engine Tweaks

[Creation Engine Tweaks](https://www.nexusmods.com/skyrimspecialedition/mods/192093) (`cetweaks.dll`, AE 1.6.1170 and
1.7.104) has a performance option, `bPathing_DoorScanCache` (on by default), that replaces the same call at `+0x64`
with a call to its own door cache. It loads before this plugin. Its code does not check for a null cell either, so the
crash can happen inside it.

1.0.1 found a changed call there and patched nothing. Since 1.0.2 the plugin checks where that call goes. When it
goes into `cetweaks.dll`, directly or through the small `jmp [rip+0]` page Creation Engine Tweaks allocates next to the
game, the plugin chains after it: a null cell is skipped as before, and every other cell goes on to Creation Engine
Tweaks' call, so its cache keeps working. The log says:

```
ID 30933 +0x64 already calls 0x... (a jump to 0x... in cetweaks.dll) (Creation Engine Tweaks' hook on the call of ID 19071); chaining after it
applied: ID 30933 +0x64 ...
a cell that is not null goes on to Creation Engine Tweaks' hook, as before
```

A call into any other module, or into memory that is not such a page, is left alone (`unknown hook, left alone`),
because we cannot know what that code expects. The same check runs in the scan on other AE builds, SE and VR, but
Creation Engine Tweaks does not support SE 1.5.97, so there it only matters if that changes. Tested with unit tests
(`tests/site_test.cpp`, on the 1.7.104 and 1.5.97 code and on fake call targets) and in game on AE 1.7.104 with
`bPathing_DoorScanCache` on: the log shows the chain line, then `applied`.

You can also set `bPathing_DoorScanCache=false` in `cetweaks_user.ini`; then this plugin patches the stock call as on
any other game.

## Log

`Documents/My Games/Skyrim Special Edition/SKSE/DoorPathNullCellFix.log` (VR: `Skyrim VR/SKSE`)

- `applied: ID 30933 +0x64 ... cave at 0x...`: the fix is active.
- `... already calls 0x... in cetweaks.dll ... chaining after it`: Creation Engine Tweaks' door cache is on; the fix is
  active in front of it (1.0.2).
- `not applied: ... already calls 0x... in <module>; unknown hook, left alone`: another plugin rewrote the call.
  Nothing was changed. Please tell us which plugin it is.
- `SE runtime: ... confirmed in game on 1.5.97` / `VR runtime: ... confirmed in game on 1.4.15` (1.1.0; up to 1.0.3:
  "not tested in game yet"): which address data the runtime uses. On VR the lines name offsets instead of IDs
  (`applied: offset 0x4911C0 +0x... (call offset 0x27A190 ...)`).
- `notice: bNotify=true (...)`: the on-screen notice setting, from your `DoorPathNullCellFix.ini` or, without one, the
  default (1.1.0).
- `not applied: the VR offsets are for Skyrim VR 1.4.15.0 only`: another VR version. Nothing was changed (1.0.3).
- `not applied: Address Library ID ... is not in this game's address library` / `... file ... was not found`: SE
  without the matching Address Library. Nothing was changed, and the game goes on (1.0.3).
- `not applied (bytes differ): ...`: your game's code is different. Nothing was changed. The lines after it, from
  `code dump for the author` to `code dump end`, are the function's bytes: please send them to us.
- `first null cell skipped this session: node ...`: once per session, the first time the fix catches a null cell, with
  what the node holds (worldspace, position).
- `null cell #N: door <FormID> (base '<name>' ...) in <cell>, location ...: its other side has no cell` (1.1.0): once
  per door per session, the door the fix stepped in for, followed by
  `door placed by A.esp > B.esp` (the plugins that hold the door reference; the last one wins),
  `linked door ...` (the door on the other side: gone, or there with "no parent cell", with its plugins),
  `searched by ...` (the player's quest-marker path, or not) and `stack: ...`.
- `null cell skipped N time(s) since the game started`: written on new game, load and save, when the number changed.
  Each one would have been a crash. Since 1.1.0 it is followed by one `N time(s): door ...` line per door.

A number above 0 means a door in your game leads to a cell that is not there. The plugin keeps the game running; the
door itself stays broken, so a path that needs it will go another way, or a quest marker may point at the door instead
of through it.

## Install

Requirements: [SKSE64](https://skse.silverlock.org/) and [Address Library for SKSE Plugins](https://www.nexusmods.com/skyrimspecialedition/mods/32444)
(take the main file, All in One: the same file works for 1.5.97, 1.6 and 1.7). On VR: [SKSEVR](https://skse.silverlock.org/); since 1.0.3 VR does not
need the [VR Address Library for SKSEVR](https://www.nexusmods.com/skyrimspecialedition/mods/58101) for this plugin.
The [Microsoft Visual C++ Redistributable](https://learn.microsoft.com/cpp/windows/latest-supported-vc-redist) (x64,
the latest 2015-2022 version; most setups have it already): since 1.1.0 the plugin uses the shared C runtime.

Install with your mod manager, or copy `SKSE/Plugins/DoorPathNullCellFix.dll` into `Data/SKSE/Plugins/`. It has no
`.esp`. It is safe to add or remove at any time, because it writes nothing into saves.

Settings (1.1.0, optional): the download has no ini, so a mod manager update never overwrites your edit. Without the
file the defaults apply. To change a setting, make `Data/SKSE/Plugins/DoorPathNullCellFix.ini` yourself (with a mod
manager: put it in its own small mod, or in MO2's overwrite folder) with these lines:

```ini
[Notice]
; true (the default): when the fix stops a crash, show "Door Path Null Cell Fix stopped a crash at <door> (<place>).
; See the log." on screen, at most once per door per game session. false: no notice.
bNotify=false
```

`bNotify` is the only key. `true`/`1` shows the notice, `false`/`0` turns it off; a missing key or a value not
understood keeps the default (`true`). Case, spaces, `[Section]` lines and `;`/`#` comments do not matter. The log names
the door either way. The same text is in the repo as `DoorPathNullCellFix.ini`.

Compatibility: works with everything that does not patch the same call site. Plugins that hook function 19071 itself
(at its start) are fine: the call still reaches them, and a null cell simply never gets there. Creation Engine Tweaks
rewrites the call at `+0x64` and is handled (see "Creation Engine Tweaks" above). If any other plugin has already
rewritten that call, this one logs `not applied: ... unknown hook, left alone` and stays out of the way.
Tested together with a crash-fix plugin that wraps 19071, Crash Logger SSE AE VR, and a large mod list.

## Building from source

Needs: Visual Studio 2022 (C++ desktop workload or Build Tools), CMake 3.24+, Ninja, vcpkg, and a checkout of
[alandtse/CommonLibVR](https://github.com/alandtse/CommonLibVR) (branch `ng`, 12.1 or newer).

```bat
set VCPKG_ROOT=C:\path\to\vcpkg
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release ^
  -DCMAKE_TOOLCHAIN_FILE=%VCPKG_ROOT%\scripts\buildsystems\vcpkg.cmake ^
  -DVCPKG_TARGET_TRIPLET=x64-windows-static-md ^
  -DCOMMONLIB_PATH=C:\path\to\CommonLibVR
cmake --build build --config Release
```

Run it from a "x64 Native Tools Command Prompt for VS 2022". The DLL and PDB end up in `build/`.

## Credits and licence

- Fix and plugin: Dopem. GNU GPL v3 or later, see `LICENSE` and `NOTICE`. You may use, change and redistribute it,
  and build on it, as long as what you share stays under the GPL with its source available, and you keep the credit
  "Door Path Null Cell Fix by Dopem" with a link to https://github.com/Dopem00/Door-Path-Null-Cell-Fix (an additional
  term under GPL v3 section 7(b), written in `NOTICE`).
- Built on [CommonLibSSE NG](https://github.com/alandtse/CommonLibSSE-NG) (GPL-3.0-or-later with the Modding and
  Linking Exceptions), [spdlog](https://github.com/gabime/spdlog) and [{fmt}](https://github.com/fmtlib/fmt) (MIT),
  [Xbyak](https://github.com/herumi/xbyak) (BSD-3), DirectXMath and DirectXTK (MIT) and rapidcsv (BSD-3); their
  licence texts are in `THIRD-PARTY-NOTICES.txt`.
- [Address Library for SKSE Plugins](https://www.nexusmods.com/skyrimspecialedition/mods/32444) by meh321, and the
  [VR Address Library](https://github.com/alandtse/skyrim_vr_address_library) data by alandtse.
- Found from a crash log read by hand. Thanks to everyone who wrote crash loggers.

## Thanks

- Lockwoodbr: reported the VR start error in 1.0.2 and tested 1.0.3 on Skyrim VR 1.4.15 (applied).
- BlockCode: tested 1.0.3 on Skyrim SE 1.5.97 and posted the log (applied), 20 Dec 2026.
