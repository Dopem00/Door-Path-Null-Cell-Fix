// Door Path Null Cell Fix - SPDX-License-Identifier: GPL-3.0-or-later (see LICENSE and NOTICE)
#include "PCH.h"
#include "LogFile.h"
#include "Notice.h"
#include "Site.h"
#include "Targets.h"

// Door Path Null Cell Fix.
//
// The door search behind every long path (the HUD quest-marker path and NPC travel alike: TeleportDoorSearch, AE
// ExpandNode = Address Library ID 30933) expands one node at a time. A node is { +0x08 bool exterior, +0x10
// TESWorldSpace*, +0x18 TESObjectCELL* }. For an interior node it calls ID 19071 with node->cell, which locks
// cell->spinLock (cell+0x120 on AE) and collects the cell's teleport doors into the search's door array.
//
// A child node is built from the far side of each door (its linked door L): when L has no worldspace the child is an
// interior node whose cell is L->parentCell, with no null check. A persistent door whose parentCell is null at runtime
// therefore gives a node with cell == null, and the next ExpandNode locks address 0x120: CTD at SkyrimSE+1B4D9F
// (Mutex::Lock) on 1.7.104.
//
// The fix: the one call to 19071 inside ExpandNode (AE +0x64, 0x1404E4D54 on 1.7.104) goes to a small cave. A cell
// that is not null jumps straight on to 19071 with every register and the stack untouched, so the call is exactly the
// game's own. A null cell returns without collecting. ExpandNode clears the door array (size = 0, +0x48) before that
// call, so the node simply has no children and the search goes on with the other nodes.
//
// AE 1.7.104, ExpandNode:
//   +0x30 mov r13,rdx             ; the node
//   +0x39 lea rbx,[rcx+0x1C0]     ; the door array
//   +0x48 mov [rbx+0x10],r15d     ; size = 0
//   +0x60 mov rcx,[r13+0x18]      ; node->cell
//   +0x64 call 19071              ; <-- patched; the result (rax) is not used after it
//
// SE 1.5.97 / VR 1.4.15 (both confirmed in game, 1.0.3): 19071 is SE ID 18602 (meh321's SE->AE address match maps SE 0x140268BC0
// onto AE 1.6.318 0x14027B980 = 19071). ExpandNode is SE ID 30122 (0x140481220, named TeleportDoorSearch::Func1 in the
// public 1.5.97 names; its neighbour AE 30934 is SE 30123 in se_ae.csv). On those runtimes the call is found by
// scanning the function for "mov rcx,[reg+0x18] / call 18602" and patched only if exactly one such call exists. VR
// uses the same functions at fixed offsets (VR 0x1404911C0 and 0x14027A190, from the VR Address Library's addrlib.csv
// source table; its shipped database does not carry these IDs).
//
// 1.0.2: when Creation Engine Tweaks already turned that call into a call of its own, the cave chains to it (Site.h).
// 1.0.3: no REL::ID on SE or VR, which ended SkyrimVR at start on the missing ID 30122 (Targets.h).
// 1.1.0: OnNullCell also tells Notice.cpp which door led to the null cell (log + on-screen notice). The cave, the patch
// site and the byte checks are the same as in 1.0.3.

namespace
{
	constexpr auto kName = "DoorPathNullCellFix"sv;

	using targets::Target;

	constexpr std::size_t kScanSize = 0x100;  // the call sits at +0x64 on AE; the setup before it is short on every build

	// AE 1.7.104, ExpandNode +0x60: mov rcx,[r13+0x18] / call 19071
	constexpr std::array<std::uint8_t, 5> kAECallBytes{ 0x49, 0x8B, 0x4D, 0x18, 0xE8 };

	std::atomic<std::uint64_t> g_skipped{ 0 };
	std::atomic<bool>          g_detailLogged{ false };
	std::uint64_t              g_lastLogged{ 0 };
	bool                       g_applied{ false };

	void SetupLog()
	{
		const auto path = SKSE::log::log_directory();
		if (!path) {
			return;
		}
		auto sink = std::make_shared<spdlog::sinks::ostream_sink_mt>(dpncf::OpenLog(*path / std::format("{}.log", kName)));
		auto log = std::make_shared<spdlog::logger>(std::string(kName), std::move(sink));
		log->set_level(spdlog::level::info);
		log->flush_on(spdlog::level::info);
		spdlog::set_default_logger(std::move(log));
		spdlog::set_pattern("[%Y-%m-%d %H:%M:%S.%e] [%l] %v");
	}

	// raw read that survives a bad pointer; kept free of C++ objects so __try is allowed
	template <class T>
	bool SafeRead(std::uintptr_t a_addr, T& a_out)
	{
		__try {
			a_out = *reinterpret_cast<const volatile T*>(a_addr);
			return true;
		} __except (EXCEPTION_EXECUTE_HANDLER) {
			return false;
		}
	}

	bool SafeCopy(void* a_out, std::uintptr_t a_addr, std::size_t a_size)
	{
		__try {
			std::memcpy(a_out, reinterpret_cast<const void*>(a_addr), a_size);
			return true;
		} __except (EXCEPTION_EXECUTE_HANDLER) {
			return false;
		}
	}

	// the running game for Site.h
	struct GameMemory : site::Memory
	{
		bool Read(std::uintptr_t a_addr, void* a_out, std::size_t a_size) const override { return SafeCopy(a_out, a_addr, a_size); }

		std::string ModuleOf(std::uintptr_t a_addr) const override
		{
			HMODULE mod = nullptr;
			if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
					reinterpret_cast<LPCWSTR>(a_addr), &mod) ||
				!mod) {
				return {};
			}
			wchar_t    path[MAX_PATH]{};
			const auto n = GetModuleFileNameW(mod, path, MAX_PATH);
			if (n == 0) {
				return "a module with no name";
			}
			const std::wstring_view full(path, n);
			const auto              name = full.substr(full.find_last_of(L"\\/") + 1);
			std::string             out;
			for (const auto c : name) {
				out += c < 0x80 ? static_cast<char>(c) : '?';
			}
			return out;
		}
	};

	// "0x.. in cetweaks.dll", "0x.. (a jump to 0x.. in x.dll)" or "0x.. in unknown memory"
	std::string Where(const site::Found& a_found)
	{
		if (!a_found.resolved) {
			return std::format("0x{:X} in unknown memory", a_found.target);
		}
		if (a_found.resolved == a_found.target) {
			return std::format("0x{:X} in {}", a_found.target, a_found.module);
		}
		return std::format("0x{:X} (a jump to 0x{:X} in {})", a_found.target, a_found.resolved, a_found.module);
	}

	// what the node says about itself, read without trusting anything; the offsets are the AE layout
	void LogNode(std::uintptr_t a_node, std::uintptr_t a_doors)
	{
		std::string    text = std::format("node 0x{:X}", a_node);
		std::uint8_t   exterior = 0;
		std::uintptr_t world = 0;
		std::uintptr_t parent = 0;
		float          cost = 0.0f;
		float          pos[3]{};
		if (a_node && SafeRead(a_node + 0x08, exterior) && SafeRead(a_node + 0x10, world) && SafeRead(a_node + 0x00, cost)) {
			text += std::format(", exterior {}, cost {:.1f}", exterior != 0, cost);
			if (world) {
				std::uint32_t formID = 0;
				std::uint8_t  formType = 0;
				if (SafeRead(world + 0x14, formID) && SafeRead(world + 0x1A, formType) &&
					formType == static_cast<std::uint8_t>(RE::FormType::WorldSpace)) {
					text += std::format(", worldspace {:08X}", formID);
				} else {
					text += std::format(", worldspace pointer 0x{:X} (not a worldspace)", world);
				}
			} else {
				text += ", no worldspace";
			}
			if (SafeRead(a_node + 0x40, parent) && SafeRead(a_node + 0x28, pos[0]) && SafeRead(a_node + 0x2C, pos[1]) &&
				SafeRead(a_node + 0x30, pos[2]) && parent) {
				text += std::format(", position {:.0f},{:.0f},{:.0f}", pos[0], pos[1], pos[2]);
			}
		} else {
			text += " (not readable)";
		}
		logger::warn("first null cell skipped this session: {}, door array 0x{:X}; a door on the path leads to a cell that is not there (see README)",
			text, a_doors);
	}

	// the cave's null branch: rcx = the node (as read by the cave), rdx = the door array; returns 0 in rax
	std::uint64_t OnNullCell(std::uintptr_t a_node, std::uintptr_t a_doors)
	{
		g_skipped.fetch_add(1, std::memory_order_relaxed);
		if (!g_detailLogged.exchange(true)) {
			LogNode(a_node, a_doors);
		}
		dpncf::notice::Record(a_node);
		return 0;
	}

	// replaces "call 19071": a cell that is not null jumps on to 19071 with all registers and the stack as the game set
	// them (the return address is the game's own); a null cell goes to OnNullCell, which returns to the game
	struct Cave : Xbyak::CodeGenerator
	{
		Cave(int a_nodeReg, std::uintptr_t a_callee, std::uintptr_t a_onNull)
		{
			Xbyak::Label null;
			test(rcx, rcx);
			jz(null);
			mov(rax, a_callee);
			jmp(rax);
			L(null);
			if (a_nodeReg != rcx.getIdx()) {
				mov(rcx, Xbyak::Reg64(a_nodeReg));
			}
			mov(rax, a_onNull);
			jmp(rax);
		}
	};

	// "ID 30933" on AE / SE, "offset 0x4911C0" on VR (the IDs are not looked up there)
	std::string FuncName(const Target& a_target)
	{
		return a_target.lookup == targets::Lookup::kFixed ? std::format("offset 0x{:X}", a_target.expandNodeOffset) :
		                                                    std::format("ID {}", a_target.expandNodeID);
	}

	std::string CalleeName(const Target& a_target)
	{
		return a_target.lookup == targets::Lookup::kFixed ? std::format("offset 0x{:X}", a_target.collectDoorsOffset) :
		                                                    std::format("ID {}", a_target.collectDoorsID);
	}

	void LogCode(const Target& a_target, std::uintptr_t a_func)
	{
		logger::warn("code dump for the author: {} {} {} at +0x{:X}, {} bytes:", a_target.runtime,
			REL::Module::get().version().string("."sv), FuncName(a_target), a_func - REL::Module::get().base(), kScanSize);
		const auto code = reinterpret_cast<const std::uint8_t*>(a_func);
		for (std::size_t line = 0; line < kScanSize; line += 32) {
			std::string hex;
			for (std::size_t i = line; i < line + 32; ++i) {
				hex += std::format("{:02X} ", code[i]);
			}
			hex.pop_back();
			logger::warn("  +{:03X}: {}", line, hex);
		}
		logger::warn("code dump end");
	}

	// AE only: both IDs are in every AE address library, and the AE path is the one tested in game. The one REL::ID in
	// this plugin (tests/site_test.cpp checks that): REL::ID ends the game on a missing ID.
	std::pair<std::uintptr_t, std::uintptr_t> ResolveAE(const Target& a_target)
	{
		return { REL::ID(a_target.expandNodeID).address(), REL::ID(a_target.collectDoorsID).address() };
	}

	// SE/VR: {ExpandNode, door collector}, or nothing (with one log line); never ends the game. SE looks the IDs up
	// through REL::Offset2ID, which does not fail on a missing ID or file the way REL::ID does; VR 1.4.15 uses fixed
	// offsets (the IDs are not in the VR Address Library's database, see Targets.h).
	std::optional<std::pair<std::uintptr_t, std::uintptr_t>> ResolveSE(const Target& a_target, const REL::Version& a_ver)
	{
		const auto base = REL::Module::get().base();
		if (a_target.lookup == targets::Lookup::kFixed) {
			if (a_ver != REL::Version(targets::kVRVersion)) {
				logger::warn("not applied: the VR offsets are for Skyrim VR 1.4.15.0 only, nothing patched");
				return std::nullopt;
			}
			return std::pair{ base + a_target.expandNodeOffset, base + a_target.collectDoorsOffset };
		}

		// CommonLib ends the game when the address library file is missing; here that is one log line
		const auto      file = std::format("Data/SKSE/Plugins/version-{}.bin", a_ver.string());
		std::error_code ec;
		if (!std::filesystem::exists(file, ec)) {
			logger::warn("not applied: the Address Library file {} was not found (install Address Library for SKSE Plugins), nothing patched", file);
			return std::nullopt;
		}
		const REL::Offset2ID table;
		const auto           found = targets::FindIDs(table, a_target);
		for (const auto [id, offset] : { std::pair{ a_target.expandNodeID, found[0] }, std::pair{ a_target.collectDoorsID, found[1] } }) {
			if (offset == 0) {
				logger::warn("not applied: Address Library ID {} is not in this game's address library, nothing patched", id);
				return std::nullopt;
			}
		}
		return std::pair{ base + found[0], base + found[1] };
	}

	// 1.1.0, the notice's game functions (Targets.h): fixed offsets on VR, else the loaded address library's table, which
	// never fails on a missing ID; a missing one is one info line and only drops that detail
	std::array<std::uintptr_t, 5> ResolveNotice(const Target& a_target)
	{
		const auto                    base = REL::Module::get().base();
		std::array<std::uintptr_t, 5> out{};
		if (a_target.lookup == targets::Lookup::kFixed) {
			for (std::size_t i = 0; i < out.size(); ++i) {
				out[i] = base + a_target.notice[i];
			}
			return out;
		}
		const REL::Offset2ID table;
		const auto           found = targets::FindAll(table, a_target.notice);
		for (std::size_t i = 0; i < out.size(); ++i) {
			if (found[i] == 0) {
				logger::info("notice: Address Library ID {} is not in this game's address library; the log has less detail", a_target.notice[i]);
			} else {
				out[i] = base + found[i];
			}
		}
		return out;
	}

	void Install()
	{
		const auto ver = REL::Module::get().version();
		logger::info("Skyrim {}", ver.string("."sv));

		const Target& target = targets::For(REL::Module::IsVR(), REL::Module::IsAE());
		if (target.lookup == targets::Lookup::kFixed) {
			logger::info("VR runtime: the offsets come from public address data (VR Address Library's addrlib.csv) and are {}; patched only on an exact match",
				target.tested ? "confirmed in game on 1.4.15"sv : "not tested in game yet"sv);
		} else if (target.lookup == targets::Lookup::kOffset2ID) {
			logger::info("{} runtime: the IDs for it come from public address data and are {}; patched only on an exact match", target.runtime,
				target.tested ? "confirmed in game on 1.5.97"sv : "not tested in game yet"sv);
		}

		std::uintptr_t func = 0;
		std::uintptr_t callee = 0;
		if (target.lookup == targets::Lookup::kID) {
			std::tie(func, callee) = ResolveAE(target);
		} else if (const auto addresses = ResolveSE(target, ver)) {
			std::tie(func, callee) = *addresses;
		} else {
			return;
		}

		const GameMemory mem;
		site::Found      found;
		if (target.callOffset) {
			found = site::AtSite(mem, func + target.callOffset - 4, kAECallBytes, callee);
			if (found.kind == site::Kind::kForeign) {
				logger::warn("not applied: {} +0x{:X} already calls {}; unknown hook, left alone", FuncName(target),
					target.callOffset, Where(found));
				return;
			}
			if (found.kind == site::Kind::kNone) {
				// a different AE build: fall back to the scan, which still demands the exact call (or cetweaks' call)
				logger::info("{} +0x{:X} is not \"mov rcx,[r13+0x18] / call {}\"; scanning the function", FuncName(target),
					target.callOffset, CalleeName(target));
			}
		}
		if (found.kind == site::Kind::kNone) {
			found = site::Scan(mem, func, kScanSize, callee);
			if (found.kind == site::Kind::kNone) {
				logger::warn("not applied (bytes differ): {} at 0x{:X} has {} \"mov rcx,[reg+0x18] / call {}\"{} in its first 0x{:X} bytes, need exactly 1; nothing patched",
					FuncName(target), func, found.stock, CalleeName(target),
					found.chained ? std::format(" and {} into cetweaks.dll", found.chained) : std::string(), kScanSize);
				LogCode(target, func);
				return;
			}
		}
		const auto mov = found.mov;
		if (found.kind == site::Kind::kChain) {
			// Creation Engine Tweaks' bPathing_DoorScanCache: keep its call for every cell that is not null
			logger::info("{} +0x{:X} already calls {} (Creation Engine Tweaks' hook on the call of {}); chaining after it",
				FuncName(target), mov + 4 - func, Where(found), CalleeName(target));
		}

		dpncf::notice::Init(ResolveNotice(target));
		const auto call = mov + 4;
		Cave       code(found.reg, found.target, reinterpret_cast<std::uintptr_t>(&OnNullCell));
		code.ready();
		// the SKSE trampoline is executable memory within rel32 reach of the game
		auto&      trampoline = SKSE::GetTrampoline();
		const auto cave = reinterpret_cast<std::uintptr_t>(trampoline.allocate(code.getSize()));
		std::memcpy(reinterpret_cast<void*>(cave), code.getCode(), code.getSize());
		FlushInstructionCache(GetCurrentProcess(), reinterpret_cast<void*>(cave), code.getSize());
		const auto rel = static_cast<std::int64_t>(cave) - static_cast<std::int64_t>(call + 5);
		if (rel < INT32_MIN || rel > INT32_MAX) {
			logger::warn("not applied: no code memory within call reach of the game (cave at 0x{:X}), nothing patched", cave);
			return;
		}

		std::array<std::uint8_t, 5> expected{};
		std::memcpy(expected.data(), reinterpret_cast<const void*>(call), expected.size());
		std::array<std::uint8_t, 5> patch{ 0xE8 };
		const auto                  rel32 = static_cast<std::int32_t>(rel);
		std::memcpy(patch.data() + 1, &rel32, sizeof(rel32));
		if (!REL::safe_write(call, patch.data(), patch.size(), expected)) {
			logger::warn("not applied: the write check at 0x{:X} failed, nothing patched", call);
			return;
		}

		g_applied = true;
		logger::info("applied: {} +0x{:X} (call {} with the node's cell) skips a null cell; node register r{}, cave at 0x{:X}",
			FuncName(target), call - func, CalleeName(target), found.reg, cave);
		if (found.kind == site::Kind::kChain) {
			logger::info("a cell that is not null goes on to Creation Engine Tweaks' hook, as before");
		}
		if (!target.tested) {
			logger::info("{} {}: the code matched the expected pattern; please tell the author (GitHub or Nexus) that it applied on your runtime",
				target.runtime, ver.string("."sv));
		}
	}

	void ReportCount()
	{
		const auto count = g_skipped.load(std::memory_order_relaxed);
		if (g_applied && count != g_lastLogged) {
			logger::info("null cell skipped {} time(s) since the game started; each would have been a crash in Mutex::Lock (cell+0x120)", count);
			g_lastLogged = count;
			dpncf::notice::LogCounts();
		}
	}

	void OnMessage(SKSE::MessagingInterface::Message* a_msg)
	{
		switch (a_msg->type) {
		case SKSE::MessagingInterface::kPostLoadGame:
		case SKSE::MessagingInterface::kSaveGame:
		case SKSE::MessagingInterface::kNewGame:
			ReportCount();
			break;
		default:
			break;
		}
	}
}

SKSE_PLUGIN_LOAD(const SKSE::LoadInterface* a_skse)
{
	SKSE::Init(a_skse, { .log = false, .trampoline = true, .trampolineSize = 64 });
	SetupLog();
	logger::info("{} {} loading", kName, SKSE::GetPluginVersion().string("."sv));
	Install();
	if (const auto messaging = SKSE::GetMessagingInterface()) {
		messaging->RegisterListener(OnMessage);
	}
	return true;
}
