// Door Path Null Cell Fix - SPDX-License-Identifier: GPL-3.0-or-later (see LICENSE and NOTICE)
#pragma once
#include <algorithm>
#include <array>
#include <cctype>
#include <cstdint>
#include <cstring>
#include <optional>
#include <string>
#include <string_view>
#include <utility>

// Finding the call to patch. Kept free of the game and of CommonLib, so tests/site_test.cpp can run it on fake code.
//
// 1.0.2: Creation Engine Tweaks (cetweaks.dll, AE 1.6.1170 / 1.7.104; it does not support SE 1.5.97) with
// bPathing_DoorScanCache on turns the same call into "call <island>", where the island is a page it allocates near the
// game and fills with "[nop] jmp [rip+0] / <address in cetweaks.dll>". It loads first by name. Its hook then reaches
// the game's function for the cells it does not cache, and it does not check for a null cell either. So when the call
// goes into cetweaks.dll (directly or through such an island), the cave chains to that call for a cell that is not
// null and still skips a null cell. Any other foreign call target is left alone: we do not know what it expects.

namespace site
{
	// what the plugin reads from the running game; the tests give it fake memory
	struct Memory
	{
		virtual ~Memory() = default;
		// false when a_addr is not readable
		virtual bool        Read(std::uintptr_t a_addr, void* a_out, std::size_t a_size) const = 0;
		// the file name of the module that holds a_addr ("SkyrimSE.exe", "cetweaks.dll"), or "" for memory outside any module
		virtual std::string ModuleOf(std::uintptr_t a_addr) const = 0;
	};

	inline constexpr std::string_view kCETweaks = "cetweaks.dll";

	inline bool IsCETweaks(std::string_view a_module)
	{
		return a_module.size() == kCETweaks.size() &&
		       std::equal(a_module.begin(), a_module.end(), kCETweaks.begin(),
				   [](char a, char b) { return std::tolower(static_cast<unsigned char>(a)) == b; });
	}

	// "mov rcx,[reg+0x18]" (REX.W, 8B, mod 01 reg rcx, no SIB, disp8 0x18) followed by "call rel32"
	struct MovCall
	{
		int            reg;     // the base register of the mov
		std::uintptr_t target;  // the call's target
	};

	inline std::optional<MovCall> MovCallAt(const Memory& a_mem, std::uintptr_t a_mov)
	{
		std::array<std::uint8_t, 9> b{};
		if (!a_mem.Read(a_mov, b.data(), b.size())) {
			return std::nullopt;
		}
		if ((b[0] & 0xFE) != 0x48 || b[1] != 0x8B || (b[2] & 0xF8) != 0x48 || (b[2] & 7) == 4 || b[3] != 0x18 || b[4] != 0xE8) {
			return std::nullopt;
		}
		std::int32_t rel = 0;
		std::memcpy(&rel, b.data() + 5, sizeof(rel));
		return MovCall{ ((b[0] & 1) << 3) | (b[2] & 7), static_cast<std::uintptr_t>(a_mov + 9 + static_cast<std::intptr_t>(rel)) };
	}

	// where a foreign call target really lands: itself when it is inside a module, else the address of the
	// "jmp [rip+0] / <abs64>" island cetweaks writes (up to 15 nops before it); 0 when it is neither
	inline std::uintptr_t Resolve(const Memory& a_mem, std::uintptr_t a_target)
	{
		if (!a_mem.ModuleOf(a_target).empty()) {
			return a_target;
		}
		std::array<std::uint8_t, 16 + 6 + 8> b{};
		if (!a_mem.Read(a_target, b.data(), b.size())) {
			return 0;
		}
		std::size_t i = 0;
		while (i < 16 && b[i] == 0x90) {
			++i;
		}
		constexpr std::array<std::uint8_t, 6> kJmpRip0{ 0xFF, 0x25, 0x00, 0x00, 0x00, 0x00 };
		if (i == 16 || std::memcmp(b.data() + i, kJmpRip0.data(), kJmpRip0.size()) != 0) {
			return 0;
		}
		std::uintptr_t to = 0;
		std::memcpy(&to, b.data() + i + 6, sizeof(to));
		return a_mem.ModuleOf(to).empty() ? 0 : to;
	}

	enum class Kind
	{
		kNone,     // no call found (the bytes differ)
		kStock,    // the game's own call to the door collector: patched as in 1.0.0
		kChain,    // the call goes into cetweaks.dll: patched, a cell that is not null goes on to that call
		kForeign,  // the call goes somewhere else: left alone
	};

	struct Found
	{
		Kind           kind{ Kind::kNone };
		std::uintptr_t mov{ 0 };        // address of the mov
		int            reg{ 0 };        // the node register
		std::uintptr_t target{ 0 };     // the call's target as written in the game (19071, or the other plugin's)
		std::uintptr_t resolved{ 0 };   // where a foreign target lands (0 = not in a module)
		std::string    module;          // the module of `resolved`
		int            stock{ 0 };      // scan: calls to the door collector
		int            chained{ 0 };    // scan: calls into cetweaks.dll
	};

	inline Found Classify(const Memory& a_mem, std::uintptr_t a_mov, const MovCall& a_mc, std::uintptr_t a_callee)
	{
		Found f;
		f.mov = a_mov;
		f.reg = a_mc.reg;
		f.target = a_mc.target;
		if (a_mc.target == a_callee) {
			f.kind = Kind::kStock;
			return f;
		}
		f.resolved = Resolve(a_mem, a_mc.target);
		f.module = f.resolved ? a_mem.ModuleOf(f.resolved) : std::string();
		f.kind = IsCETweaks(f.module) ? Kind::kChain : Kind::kForeign;
		return f;
	}

	// the known site (AE +0x60): a_bytes must be there exactly ("mov rcx,[r13+0x18] / call"), else kNone
	template <std::size_t N>
	Found AtSite(const Memory& a_mem, std::uintptr_t a_mov, const std::array<std::uint8_t, N>& a_bytes, std::uintptr_t a_callee)
	{
		std::array<std::uint8_t, N> b{};
		if (!a_mem.Read(a_mov, b.data(), b.size()) || b != a_bytes) {
			return {};
		}
		const auto mc = MovCallAt(a_mem, a_mov);
		return mc ? Classify(a_mem, a_mov, *mc, a_callee) : Found{};
	}

	// every "mov rcx,[reg+0x18] / call" in the first a_size bytes of the function. Patched only when exactly one of them
	// goes to the door collector (as in 1.0.0), or none does and exactly one goes into cetweaks.dll. Calls of the same
	// shape to other targets are other game code and are not counted.
	inline Found Scan(const Memory& a_mem, std::uintptr_t a_func, std::size_t a_size, std::uintptr_t a_callee)
	{
		Found stock;
		Found chain;
		int   stocks = 0;
		int   chains = 0;
		for (std::size_t off = 0; off + 9 <= a_size; ++off) {
			const auto mc = MovCallAt(a_mem, a_func + off);
			if (!mc) {
				continue;
			}
			if (mc->target == a_callee) {
				++stocks;
				stock = Classify(a_mem, a_func + off, *mc, a_callee);
			} else if (auto f = Classify(a_mem, a_func + off, *mc, a_callee); f.kind == Kind::kChain) {
				++chains;
				chain = std::move(f);
			}
		}
		Found f = stocks == 1 && chains == 0 ? stock : stocks == 0 && chains == 1 ? chain : Found{};
		f.stock = stocks;
		f.chained = chains;
		return f;
	}
}
