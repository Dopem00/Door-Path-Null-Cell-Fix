// Door Path Null Cell Fix - SPDX-License-Identifier: GPL-3.0-or-later (see LICENSE and NOTICE)
#include "PCH.h"
#include "Notice.h"
#include "Settings.h"

// Which door the fix stepped in for (1.1.0).
//
// ExpandNode (AE 30933) builds each child node from one teleport door D of the node's cell (AE 1.7.104):
//   +0x0A6 mov rsi,[rcx+rax*8]       ; D, from the door array the call we patch fills
//   +0x3A3 call 0x140301090          ; D->extraList (+0x70): the ExtraTeleport's linked door handle (L)
//   +0x3AB call 0x1401918A0          ; L's handle -> LookupReferenceByHandle (AE 12332) -> L->parentCell (+0x60), or
//                                    ; null when the handle names no reference
//   +0x3B0 mov [rbx+0x18],rax        ; the child's cell
//   +0x3BB mov [rbx+0x20],rsi        ; the child's door: D (also when a cheaper route updates an existing node)
//   +0x3CA call 0x140191880 ...      ; +0x28/+0x2C/+0x30: L's position
// So the node whose cell is null holds, at +0x20, the door D whose other side has no cell: either L does not exist (the
// handle names no reference) or L has no parent cell. The child key is the cell pointer, so all null-cell children of
// one search share one node; it names the door of the cheapest route to "no cell".
//
// Record() runs on the search's thread, inside ExpandNode: it reads only the node's door pointer, the door's FormID and
// form type and L's position (guarded), takes the return addresses on the stack, and queues the rest as an SKSE task.
// The main thread looks the door up again by FormID (so a pointer is never trusted across threads), then reads its
// name, cell, location, plugins, its ExtraTeleport and the linked door. Each door is reported and noticed once per
// game session; every time is counted. The game functions it calls are looked up like the fix's own (no Address
// Library ID can end the game); a missing one only drops that detail. Nothing here goes through REL::ID or a CommonLib
// call that does (tests/site_test.cpp checks the source).

namespace dpncf::notice
{
	namespace
	{
		using LookupFormByID_t = RE::TESForm* (*)(RE::FormID a_formID);
		using LookupByHandle_t = bool (*)(const RE::RefHandle& a_handle, RE::NiPointer<RE::TESObjectREFR>& a_out);
		using ShowHUDMessage_t = void (*)(const char* a_text, const char* a_sound, bool a_cancelIfQueued);
		using GetCurrentLocation_t = RE::BGSLocation* (*)(const RE::TESObjectREFR* a_ref);

		constexpr std::size_t    kMaxReported = 512;  // doors kept for the counts; more are counted in total only
		constexpr std::size_t    kFrames = 24;        // return addresses taken from the search's stack
		constexpr std::size_t    kFramesLogged = 12;
		constexpr std::uintptr_t kMarkerPathSize = 0x130;  // AE 40517 ends at +0x122 (1.7.104); its call into the search is at +0xD8.
		                                                   // Measured on AE only: on SE/VR a different length can only make the
		                                                   // "searched by" label wrong, never more (the stack is logged below it)

		LookupFormByID_t     g_lookupFormByID{ nullptr };
		LookupByHandle_t     g_lookupByHandle{ nullptr };
		ShowHUDMessage_t     g_showHUDMessage{ nullptr };
		GetCurrentLocation_t g_getCurrentLocation{ nullptr };
		std::uintptr_t       g_markerPath{ 0 };
		DWORD                g_mainThread{ 0 };
		Settings             g_settings;

		struct Seen
		{
			std::uint64_t count{ 0 };
			std::uint64_t logged{ 0 };
			std::string   label;  // set on the main thread once resolved
		};

		std::mutex                              g_lock;  // g_seen, g_unlisted
		std::unordered_map<RE::FormID, Seen>    g_seen;  // by the door's FormID; 0 = a door that was not readable
		std::uint64_t                           g_unlisted{ 0 };
		std::uint64_t                           g_unlistedLogged{ 0 };
		std::uint32_t                           g_reports{ 0 };  // main thread only

		// plain fields read on the search's thread
		struct Raw
		{
			std::uintptr_t door{ 0 };    // node+0x20, only to tell "no door" from "not a reference"
			RE::FormID     formID{ 0 };  // 0 = not readable or not a reference
			std::uint8_t   formType{ 0 };
			bool           readable{ false };
			float          linkedPos[3]{};  // node+0x28: the linked door's position as the search saw it
		};

		// guarded reads only, so __try is allowed (no C++ objects to unwind)
		void ReadRaw(std::uintptr_t a_node, Raw& a_out) noexcept
		{
			__try {
				a_out.door = *reinterpret_cast<const volatile std::uintptr_t*>(a_node + 0x20);
				a_out.linkedPos[0] = *reinterpret_cast<const volatile float*>(a_node + 0x28);
				a_out.linkedPos[1] = *reinterpret_cast<const volatile float*>(a_node + 0x2C);
				a_out.linkedPos[2] = *reinterpret_cast<const volatile float*>(a_node + 0x30);
				a_out.readable = true;
				if (a_out.door) {
					a_out.formType = *reinterpret_cast<const volatile std::uint8_t*>(a_out.door + 0x1A);
					if (a_out.formType == static_cast<std::uint8_t>(RE::FormType::Reference)) {
						a_out.formID = *reinterpret_cast<const volatile RE::FormID*>(a_out.door + 0x14);
					}
				}
			} __except (EXCEPTION_EXECUTE_HANDLER) {
				a_out.formID = 0;
			}
		}

		std::string Text(const char* a_text)
		{
			return a_text && *a_text ? std::string(a_text) : std::string();
		}

		// "A.esp > B.esp > C.esp", the plugins that hold the record, in load order (the last one wins)
		std::string FileChain(const RE::TESForm* a_form)
		{
			const auto files = a_form ? a_form->sourceFiles.array : nullptr;
			if (!files || files->empty()) {
				return "(no plugin: made in game)";
			}
			std::string chain;
			for (const auto file : *files) {
				if (!chain.empty()) {
					chain += " > ";
				}
				chain += file ? std::string(file->GetFilename()) : "?"s;
			}
			return chain;
		}

		std::string FormLabel(const RE::TESForm* a_form)
		{
			if (!a_form) {
				return "none";
			}
			const auto editorID = Text(a_form->GetFormEditorID());
			return editorID.empty() ? std::format("{:08X}", a_form->GetFormID()) : std::format("{:08X} {}", a_form->GetFormID(), editorID);
		}

		// "'Name' (FormID EditorID)", or the FormID alone when the form has no name
		std::string Named(const RE::TESForm* a_form)
		{
			const auto name = a_form ? Text(a_form->GetName()) : std::string();
			return name.empty() ? FormLabel(a_form) : std::format("'{}' ({})", name, FormLabel(a_form));
		}

		std::string CellLabel(const RE::TESObjectCELL* a_cell)
		{
			if (!a_cell) {
				return "no cell";
			}
			if (a_cell->IsInteriorCell()) {
				return std::format("interior cell {}", Named(a_cell));
			}
			const auto world = a_cell->GetRuntimeData().worldSpace;
			return std::format("exterior cell {} in {}", Named(a_cell), world ? Named(world) : "an unknown worldspace"s);
		}

		std::string ModuleOf(std::uintptr_t a_addr)
		{
			HMODULE mod = nullptr;
			if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
					reinterpret_cast<LPCWSTR>(a_addr), &mod) ||
				!mod) {
				return std::format("0x{:X}", a_addr);
			}
			wchar_t    path[MAX_PATH]{};
			const auto n = GetModuleFileNameW(mod, path, MAX_PATH);
			std::string name;
			if (n == 0) {
				name = "?";
			} else {
				const std::wstring_view full(path, n);
				for (const auto c : full.substr(full.find_last_of(L"\\/") + 1)) {
					name += c < 0x80 ? static_cast<char>(c) : '?';
				}
			}
			return std::format("{}+{:X}", name, a_addr - reinterpret_cast<std::uintptr_t>(mod));
		}

		struct Event
		{
			Raw                                raw;
			std::array<std::uintptr_t, kFrames> frames{};
			std::uint16_t                      frameCount{ 0 };
			bool                               mainThread{ false };
		};

		// who ran the search: the player's quest-marker path when BuildPlayerMarkerPath is on the stack
		std::string Searcher(const Event& a_event)
		{
			bool marker = false;
			for (std::size_t i = 0; i < a_event.frameCount; ++i) {
				if (g_markerPath && a_event.frames[i] > g_markerPath && a_event.frames[i] < g_markerPath + kMarkerPathSize) {
					marker = true;
				}
			}
			std::string who = marker ? "the player's quest-marker path (PlayerCharacter::BuildPlayerMarkerPath is on the stack)"s :
			                  g_markerPath ? "not the player's quest-marker path (an NPC's trip or another path search; the stack below names it)"s :
			                                 "not known (the stack below names it)"s;
			who += a_event.mainThread ? ", main thread" : ", not the main thread";
			return who;
		}

		std::string Stack(const Event& a_event)
		{
			std::string text;
			for (std::size_t i = 0; i < a_event.frameCount && i < kFramesLogged; ++i) {
				if (!text.empty()) {
					text += ' ';
				}
				text += ModuleOf(a_event.frames[i]);
			}
			return text.empty() ? "(none taken)"s : text;
		}

		// the linked door: what the search found on the far side of a_door
		void LogLinkedDoor(RE::TESObjectREFR* a_door, const Raw& a_raw)
		{
			const RE::ExtraTeleport* teleport = nullptr;
			for (const auto& extra : a_door->extraList) {
				if (extra.GetType() == RE::ExtraDataType::kTeleport) {
					teleport = static_cast<const RE::ExtraTeleport*>(&extra);
					break;
				}
			}
			const auto pos = std::format("{:.0f} {:.0f} {:.0f}", a_raw.linkedPos[0], a_raw.linkedPos[1], a_raw.linkedPos[2]);
			if (!teleport || !teleport->teleportData) {
				logger::warn("  linked door: this door has no teleport link now (search saw the far side at {})", pos);
				return;
			}
			const auto handle = teleport->teleportData->linkedDoor.native_handle();
			if (!handle) {
				logger::warn("  linked door: none (the teleport link is empty); the search saw the far side at {}", pos);
				return;
			}
			RE::NiPointer<RE::TESObjectREFR> linked;
			if (!g_lookupByHandle) {
				logger::warn("  linked door: handle 0x{:X} (the handle lookup was not found on this runtime)", handle);
				return;
			}
			if (!g_lookupByHandle(handle, linked) || !linked) {
				logger::warn("  linked door: handle 0x{:X} names no reference: the door it leads to is gone (deleted, or its plugin removed); this is the null cell", handle);
				return;
			}
			const auto ref = linked.get();
			const auto base = ref->GetBaseObject();
			std::string state;
			if (ref->IsDeleted()) {
				state += ", deleted";
			}
			if (ref->IsDisabled()) {
				state += ", disabled";
			}
			const auto cell = ref->GetParentCell();
			logger::warn("  linked door {}{}: base {}, {}{}, at {}", FormLabel(ref), state, Named(base),
				cell ? CellLabel(cell) : "no parent cell (this is the null cell)"s,
				cell ? " now (it had none when the search ran)"sv : ""sv, pos);
			for (const auto& extra : ref->extraList) {
				if (extra.GetType() == RE::ExtraDataType::kPersistentCell) {
					const auto saved = static_cast<const RE::ExtraPersistentCell&>(extra).persistentCell;
					logger::warn("  linked door's persistent cell: {}", saved ? CellLabel(saved) : "none"s);
					break;
				}
			}
			logger::warn("  linked door placed by {}", FileChain(ref));
		}

		void Report(const Event& a_event)
		{
			const auto& raw = a_event.raw;
			const auto  number = ++g_reports;
			const auto  who = Searcher(a_event);
			std::string doorName;
			std::string where;
			std::string label;

			RE::TESObjectREFR* door = nullptr;
			if (raw.formID && g_lookupFormByID) {
				const auto form = g_lookupFormByID(raw.formID);
				door = form ? form->AsReference() : nullptr;
			}
			if (!door) {
				if (!raw.readable) {
					logger::warn("null cell #{}: the search node was not readable; searched by {}", number, who);
				} else if (!raw.door) {
					logger::warn("null cell #{}: the search node names no door; searched by {}", number, who);
				} else if (!raw.formID) {
					logger::warn("null cell #{}: the door pointer 0x{:X} is not a reference (form type {}); searched by {}", number, raw.door,
						raw.formType, who);
				} else {
					logger::warn("null cell #{}: door reference {:08X} is not in the game now{}; searched by {}", number, raw.formID,
						g_lookupFormByID ? ""sv : " (the form lookup was not found on this runtime)"sv, who);
				}
				logger::warn("  stack: {}", Stack(a_event));
				label = raw.formID ? std::format("door {:08X} (not found)", raw.formID) : "a door that was not readable"s;
			} else {
				const auto base = door->GetBaseObject();
				doorName = base ? Text(base->GetName()) : std::string();
				const auto cell = door->GetParentCell();
				if (cell) {
					where = Text(cell->GetName());
				}
				std::string place = CellLabel(cell);
				if (g_getCurrentLocation) {
					if (const auto location = g_getCurrentLocation(door)) {
						place += std::format(", location {}", Named(location));
						if (const auto name = Text(location->GetName()); !name.empty()) {
							where = name;
						}
					}
				}
				const auto pos = door->GetPosition();
				logger::warn("null cell #{}: door {} (base {}) in {}, at {:.0f} {:.0f} {:.0f}: its other side has no cell; the search took it as a dead end",
					number, FormLabel(door), Named(base), place, pos.x, pos.y, pos.z);
				logger::warn("  door placed by {}", FileChain(door));
				LogLinkedDoor(door, raw);
				logger::warn("  searched by {}", who);
				logger::warn("  stack: {}", Stack(a_event));
				label = std::format("door {} {}", FormLabel(door), doorName.empty() ? Named(base) : std::format("'{}'", doorName));
				if (!where.empty()) {
					label += std::format(" in '{}'", where);
				}
			}

			{
				std::scoped_lock lock(g_lock);
				g_seen[raw.formID].label = label;
			}

			// Report runs once per door per session (Record dedupes), so this is the "once per door" notice
			if (g_settings.notify && g_showHUDMessage) {
				const auto text = std::format("Door Path Null Cell Fix stopped a crash at {} ({}). See the log.",
					doorName.empty() ? "a door"s : doorName, where.empty() ? "unknown place"s : where);
				g_showHUDMessage(text.c_str(), nullptr, false);
			}
		}

		void ReadIni()
		{
			constexpr auto path = "Data/SKSE/Plugins/DoorPathNullCellFix.ini";
			std::ifstream  in(path);
			const bool     found = static_cast<bool>(in);
			if (found) {
				g_settings = ReadSettings(in);
			}
			logger::info("notice: bNotify={} ({}); the log line is always written", g_settings.notify,
				found ? "DoorPathNullCellFix.ini"sv : "no DoorPathNullCellFix.ini (optional, not in the download; see the README), defaults"sv);
		}
	}

	void Init(const std::array<std::uintptr_t, 5>& a_functions)
	{
		g_mainThread = GetCurrentThreadId();
		g_lookupFormByID = reinterpret_cast<LookupFormByID_t>(a_functions[0]);
		g_lookupByHandle = reinterpret_cast<LookupByHandle_t>(a_functions[1]);
		g_showHUDMessage = reinterpret_cast<ShowHUDMessage_t>(a_functions[2]);
		g_getCurrentLocation = reinterpret_cast<GetCurrentLocation_t>(a_functions[3]);
		g_markerPath = a_functions[4];
		ReadIni();
		if (!g_showHUDMessage) {
			logger::info("notice: the game's notification function was not found; the log still names the door");
		}
	}

	void Record(std::uintptr_t a_node) noexcept
	{
		try {
			Raw raw;
			if (a_node) {
				ReadRaw(a_node, raw);
			}
			{
				std::scoped_lock lock(g_lock);
				const auto       it = g_seen.find(raw.formID);
				if (it != g_seen.end()) {
					++it->second.count;
					return;
				}
				if (g_seen.size() >= kMaxReported) {
					++g_unlisted;
					return;
				}
				g_seen[raw.formID].count = 1;
			}
			const auto tasks = SKSE::GetTaskInterface();
			if (!tasks) {
				return;
			}
			auto  event = std::make_shared<Event>();
			void* frames[kFrames]{};
			event->frameCount = RtlCaptureStackBackTrace(1, static_cast<DWORD>(kFrames), frames, nullptr);
			for (std::size_t i = 0; i < event->frameCount; ++i) {
				event->frames[i] = reinterpret_cast<std::uintptr_t>(frames[i]);
			}
			event->raw = raw;
			event->mainThread = GetCurrentThreadId() == g_mainThread;
			tasks->AddTask([event]() {
				try {
					Report(*event);
				} catch (...) {
				}
			});
		} catch (...) {
		}
	}

	void LogCounts()
	{
		std::scoped_lock lock(g_lock);
		for (auto& [formID, seen] : g_seen) {
			if (seen.count != seen.logged && !seen.label.empty()) {
				logger::info("  {} time(s): {}", seen.count, seen.label);
				seen.logged = seen.count;
			}
		}
		if (g_unlisted != g_unlistedLogged) {
			logger::info("  {} time(s) for more doors than the {} the log lists", g_unlisted, kMaxReported);
			g_unlistedLogged = g_unlisted;
		}
	}
}
