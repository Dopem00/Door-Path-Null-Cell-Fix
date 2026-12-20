// Door Path Null Cell Fix - SPDX-License-Identifier: GPL-3.0-or-later (see LICENSE and NOTICE)
// Unit tests for src/Site.h: which call gets patched, and when Creation Engine Tweaks' call is chained. Since 1.0.3 also
// src/Targets.h and src/main.cpp: no target resolves through REL::ID on SE or VR (that ended SkyrimVR at start). Since
// 1.1.0 also the notice's IDs and offsets, and src/Notice.cpp: no REL::ID there at all.
// Build (x64 Native Tools Command Prompt): cl /std:c++latest /EHsc /W4 /I..\src site_test.cpp
// Run: site_test [ae_30933.bin se_30122.bin [database.csv]]  - optional: the first 0x100 bytes of AE 1.7.104 ID 30933
// and SE 1.5.97 ID 30122, read from your own game exe, for the checks against the real code (not shipped: they are the
// game's bytes); and the VR Address Library's database.csv (alandtse/skyrim_vr_address_library), for the VR offsets.
#include "Site.h"
#include "Targets.h"

#include <cctype>
#include <cstdio>
#include <string>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <map>
#include <sstream>
#include <vector>

namespace
{
	int g_failed = 0;
	int g_passed = 0;

	void Check(bool a_ok, const char* a_what, int a_line)
	{
		if (a_ok) {
			++g_passed;
		} else {
			++g_failed;
			std::printf("FAIL line %d: %s\n", a_line, a_what);
		}
	}
#define CHECK(x) Check((x), #x, __LINE__)

	// fake memory: byte regions, and module ranges with names
	struct FakeMemory : site::Memory
	{
		std::map<std::uintptr_t, std::vector<std::uint8_t>>          regions;
		std::vector<std::pair<std::pair<std::uintptr_t, std::uintptr_t>, std::string>> modules;

		bool Read(std::uintptr_t a_addr, void* a_out, std::size_t a_size) const override
		{
			for (const auto& [base, bytes] : regions) {
				if (a_addr >= base && a_addr + a_size <= base + bytes.size()) {
					std::memcpy(a_out, bytes.data() + (a_addr - base), a_size);
					return true;
				}
			}
			return false;
		}

		std::string ModuleOf(std::uintptr_t a_addr) const override
		{
			for (const auto& [range, name] : modules) {
				if (a_addr >= range.first && a_addr < range.second) {
					return name;
				}
			}
			return {};
		}

		std::vector<std::uint8_t>& At(std::uintptr_t a_base, std::size_t a_size)
		{
			auto& r = regions[a_base];
			r.resize(a_size, 0xCC);
			return r;
		}
	};

	constexpr std::uintptr_t kExe = 0x140000000;
	constexpr std::uintptr_t kExeEnd = 0x143000000;
	constexpr std::uintptr_t kFunc = 0x1404E4CF0;     // AE 1.7.104 ID 30933
	constexpr std::uintptr_t kCallee = 0x1402C3060;   // AE 1.7.104 ID 19071
	constexpr std::uintptr_t kCet = 0x7FFA10000000;   // a fake cetweaks.dll, out of rel32 reach as in the real game
	constexpr std::uintptr_t kCetHook = kCet + 0x1234;
	constexpr std::uintptr_t kOther = 0x7FFA20000000;  // some other plugin
	constexpr std::uintptr_t kIsland = 0x150000000;   // a page near the game, outside any module
	constexpr std::array<std::uint8_t, 5> kAECallBytes{ 0x49, 0x8B, 0x4D, 0x18, 0xE8 };

	void WriteCall(std::vector<std::uint8_t>& a_code, std::uintptr_t a_base, std::size_t a_mov, std::uint8_t a_rex, std::uint8_t a_modrm,
		std::uintptr_t a_to)
	{
		const std::uint8_t mov[4]{ a_rex, 0x8B, a_modrm, 0x18 };
		std::memcpy(a_code.data() + a_mov, mov, 4);
		a_code[a_mov + 4] = 0xE8;
		const auto rel = static_cast<std::int32_t>(static_cast<std::int64_t>(a_to) - static_cast<std::int64_t>(a_base + a_mov + 9));
		std::memcpy(a_code.data() + a_mov + 5, &rel, 4);
	}

	// cetweaks' island: optional nop, jmp [rip+0], the absolute address
	void WriteIsland(FakeMemory& a_mem, std::uintptr_t a_at, bool a_nop, std::uintptr_t a_to)
	{
		auto&       r = a_mem.At(a_at, 0x1000);
		std::size_t i = 0;
		if (a_nop) {
			r[i++] = 0x90;
		}
		const std::uint8_t jmp[6]{ 0xFF, 0x25, 0, 0, 0, 0 };
		std::memcpy(r.data() + i, jmp, 6);
		std::memcpy(r.data() + i + 6, &a_to, 8);
	}

	FakeMemory Game()
	{
		FakeMemory m;
		m.modules.push_back({ { kExe, kExeEnd }, "SkyrimSE.exe" });
		m.modules.push_back({ { kCet, kCet + 0x200000 }, "cetweaks.dll" });
		m.modules.push_back({ { kOther, kOther + 0x100000 }, "OtherPlugin.dll" });
		return m;
	}

	// a synthetic AE function: the exterior call at +0x55 (mov rcx,[r13+0x10]) and the interior call at +0x60
	FakeMemory AE(std::uintptr_t a_interiorTo)
	{
		auto  m = Game();
		auto& code = m.At(kFunc, 0x100);
		WriteCall(code, kFunc, 0x55, 0x49, 0x4D, 0x1402C0000);
		code[0x58] = 0x10;  // disp8 0x10: the worldspace, not the cell
		WriteCall(code, kFunc, 0x60, 0x49, 0x4D, a_interiorTo);
		return m;
	}

	std::vector<std::uint8_t> Load(const char* a_path)
	{
		std::ifstream f(a_path, std::ios::binary);
		return { std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>() };
	}

	void Synthetic()
	{
		using site::Kind;
		// module name check
		CHECK(site::IsCETweaks("cetweaks.dll"));
		CHECK(site::IsCETweaks("CETweaks.DLL"));
		CHECK(!site::IsCETweaks("cetweaks.dll.bak"));
		CHECK(!site::IsCETweaks("xcetweaks.dll"));
		CHECK(!site::IsCETweaks(""));

		// stock AE: patched at +0x64 with r13, as 1.0.1
		{
			const auto m = AE(kCallee);
			const auto f = site::AtSite(m, kFunc + 0x60, kAECallBytes, kCallee);
			CHECK(f.kind == Kind::kStock);
			CHECK(f.mov + 4 - kFunc == 0x64);
			CHECK(f.reg == 13);
			CHECK(f.target == kCallee);
			const auto s = site::Scan(m, kFunc, 0x100, kCallee);
			CHECK(s.kind == Kind::kStock && s.mov == kFunc + 0x60 && s.stock == 1 && s.chained == 0);
		}
		// AE, cetweaks' island (with and without the alignment nop): chained to the island, which lands in cetweaks.dll
		for (const bool nop : { true, false }) {
			auto m = AE(kIsland);
			WriteIsland(m, kIsland, nop, kCetHook);
			const auto f = site::AtSite(m, kFunc + 0x60, kAECallBytes, kCallee);
			CHECK(f.kind == Kind::kChain);
			CHECK(f.target == kIsland);
			CHECK(f.resolved == kCetHook);
			CHECK(f.module == "cetweaks.dll");
			CHECK(f.reg == 13);
			const auto s = site::Scan(m, kFunc, 0x100, kCallee);
			CHECK(s.kind == Kind::kChain && s.mov == kFunc + 0x60 && s.stock == 0 && s.chained == 1);
		}
		// AE, a call straight into cetweaks.dll (if it ever loads within reach): chained
		{
			auto m = Game();
			m.modules.push_back({ { 0x160000000, 0x160100000 }, "CETWEAKS.dll" });
			auto& code = m.At(kFunc, 0x100);
			WriteCall(code, kFunc, 0x60, 0x49, 0x4D, 0x160000500);
			const auto f = site::AtSite(m, kFunc + 0x60, kAECallBytes, kCallee);
			CHECK(f.kind == Kind::kChain && f.target == 0x160000500 && f.resolved == 0x160000500);
		}
		// AE, an island into another plugin: left alone, named
		{
			auto m = AE(kIsland);
			WriteIsland(m, kIsland, true, kOther + 0x40);
			const auto f = site::AtSite(m, kFunc + 0x60, kAECallBytes, kCallee);
			CHECK(f.kind == Kind::kForeign);
			CHECK(f.module == "OtherPlugin.dll");
			const auto s = site::Scan(m, kFunc, 0x100, kCallee);
			CHECK(s.kind == Kind::kNone && s.stock == 0 && s.chained == 0);
		}
		// AE, a call to other game code (inside SkyrimSE.exe): left alone
		{
			const auto m = AE(0x1402C4000);
			const auto f = site::AtSite(m, kFunc + 0x60, kAECallBytes, kCallee);
			CHECK(f.kind == Kind::kForeign && f.module == "SkyrimSE.exe");
		}
		// AE, a call into memory that is no island (another trampoline form): left alone, unknown memory
		{
			auto  m = AE(kIsland);
			auto& r = m.At(kIsland, 0x100);
			const std::uint8_t movRaxJmp[12]{ 0x48, 0xB8, 0, 0, 0, 0, 0, 0, 0, 0, 0xFF, 0xE0 };
			std::memcpy(r.data(), movRaxJmp, sizeof(movRaxJmp));
			std::memcpy(r.data() + 2, &kCetHook, 8);
			const auto f = site::AtSite(m, kFunc + 0x60, kAECallBytes, kCallee);
			CHECK(f.kind == Kind::kForeign && f.resolved == 0 && f.module.empty());
		}
		// AE, an island whose address is outside every module: left alone
		{
			auto m = AE(kIsland);
			WriteIsland(m, kIsland, false, 0x7FFA30000000);
			const auto f = site::AtSite(m, kFunc + 0x60, kAECallBytes, kCallee);
			CHECK(f.kind == Kind::kForeign && f.resolved == 0);
		}
		// AE, a target that cannot be read: left alone
		{
			const auto m = AE(0x170000000);
			const auto f = site::AtSite(m, kFunc + 0x60, kAECallBytes, kCallee);
			CHECK(f.kind == Kind::kForeign && f.resolved == 0);
		}
		// AE, a jmp (E9) written over the call: not the expected bytes, the scan finds nothing
		{
			auto m = AE(kCallee);
			m.regions[kFunc][0x64] = 0xE9;
			CHECK(site::AtSite(m, kFunc + 0x60, kAECallBytes, kCallee).kind == Kind::kNone);
			CHECK(site::Scan(m, kFunc, 0x100, kCallee).kind == Kind::kNone);
		}
		// another AE build: the call moved to +0x70 with a different register; the fixed site misses, the scan finds it
		{
			auto  m = Game();
			auto& code = m.At(kFunc, 0x100);
			WriteCall(code, kFunc, 0x70, 0x48, 0x4B, kCallee);  // mov rcx,[rbx+0x18]
			CHECK(site::AtSite(m, kFunc + 0x60, kAECallBytes, kCallee).kind == Kind::kNone);
			const auto s = site::Scan(m, kFunc, 0x100, kCallee);
			CHECK(s.kind == Kind::kStock && s.mov == kFunc + 0x70 && s.reg == 3);
		}
		// scan: two stock calls, or a stock call and a cetweaks call, or two cetweaks calls: nothing patched
		{
			auto  m = Game();
			auto& code = m.At(kFunc, 0x100);
			WriteCall(code, kFunc, 0x20, 0x49, 0x4D, kCallee);
			WriteCall(code, kFunc, 0x60, 0x49, 0x4D, kCallee);
			const auto s = site::Scan(m, kFunc, 0x100, kCallee);
			CHECK(s.kind == Kind::kNone && s.stock == 2);
		}
		{
			auto  m = Game();
			auto& code = m.At(kFunc, 0x100);
			WriteCall(code, kFunc, 0x20, 0x49, 0x4D, kCallee);
			WriteCall(code, kFunc, 0x60, 0x49, 0x4D, kIsland);
			WriteIsland(m, kIsland, true, kCetHook);
			const auto s = site::Scan(m, kFunc, 0x100, kCallee);
			CHECK(s.kind == Kind::kNone && s.stock == 1 && s.chained == 1);
		}
		{
			auto  m = Game();
			auto& code = m.At(kFunc, 0x100);
			WriteCall(code, kFunc, 0x20, 0x49, 0x4D, kIsland);
			WriteCall(code, kFunc, 0x60, 0x49, 0x4D, kIsland);
			WriteIsland(m, kIsland, true, kCetHook);
			const auto s = site::Scan(m, kFunc, 0x100, kCallee);
			CHECK(s.kind == Kind::kNone && s.stock == 0 && s.chained == 2);
		}
		// scan: rsp/r12 as the base needs a SIB byte and is not this pattern
		{
			auto  m = Game();
			auto& code = m.At(kFunc, 0x100);
			WriteCall(code, kFunc, 0x60, 0x49, 0x4C, kCallee);
			CHECK(site::Scan(m, kFunc, 0x100, kCallee).kind == Kind::kNone);
		}
		// a function that cannot be read
		{
			const auto m = Game();
			CHECK(site::AtSite(m, kFunc + 0x60, kAECallBytes, kCallee).kind == Kind::kNone);
			CHECK(site::Scan(m, kFunc, 0x100, kCallee).kind == Kind::kNone);
		}
	}

	// 1.0.3: how each runtime finds the two functions. REL::ID ends the game on an ID the address library does not
	// have; VR's shipped database has neither 30122 nor 18602, so VR must never use it.
	struct Entry
	{
		std::uint64_t id;
		std::uint64_t offset;
	};

	std::string MainSource(const char* a_file = "main.cpp")
	{
		const auto    path = std::filesystem::path(__FILE__).parent_path() / ".." / "src" / a_file;
		std::ifstream f(path, std::ios::binary);
		std::ostringstream text;
		text << f.rdbuf();
		// code only: drop // comments
		std::string out;
		std::istringstream in(text.str());
		for (std::string line; std::getline(in, line);) {
			if (const auto c = line.find("//"); c != std::string::npos) {
				line.resize(c);
			}
			out += line + "\n";
		}
		return out;
	}

	std::size_t Count(const std::string& a_text, std::string_view a_what)
	{
		std::size_t n = 0;
		for (auto at = a_text.find(a_what); at != std::string::npos; at = a_text.find(a_what, at + 1)) {
			++n;
		}
		return n;
	}

	void Targets()
	{
		using targets::Lookup;
		// VR: never REL::ID, whatever IsAE says; fixed offsets = addrlib.csv's VR addresses of 30122 / 18602, 1.4.15.0 only
		CHECK(&targets::For(true, false) == &targets::kVR);
		CHECK(&targets::For(true, true) == &targets::kVR);
		CHECK(targets::kVR.lookup == Lookup::kFixed);
		CHECK(targets::kVR.expandNodeOffset == 0x1404911C0 - kExe);
		CHECK(targets::kVR.collectDoorsOffset == 0x14027A190 - kExe);
		CHECK((targets::kVRVersion == std::array<std::uint16_t, 4>{ 1, 4, 15, 0 }));
		CHECK(targets::kVR.callOffset == 0 && targets::kVR.tested);  // confirmed in game by Lockwoodbr (1.0.3)
		// SE: the IDs through REL::Offset2ID, never REL::ID
		CHECK(&targets::For(false, false) == &targets::kSE);
		CHECK(targets::kSE.lookup == Lookup::kOffset2ID);
		CHECK(targets::kSE.expandNodeID == 30122 && targets::kSE.collectDoorsID == 18602);
		CHECK(targets::kSE.tested);  // confirmed in game by BlockCode (1.0.3)
		// AE: unchanged (REL::ID, 30933 / 19071, the known call at +0x64)
		CHECK(&targets::For(false, true) == &targets::kAE);
		CHECK(targets::kAE.lookup == Lookup::kID && targets::kAE.expandNodeID == 30933 && targets::kAE.collectDoorsID == 19071 &&
			  targets::kAE.callOffset == 0x64);
		// the Offset2ID lookup: SE 1.5.97's offsets (offsets-1-5-97-0.csv); a missing or zero entry is 0, never a throw
		{
			const std::vector<Entry> table{ { 18601, 0x268B00 }, { 18602, 0x268BC0 }, { 30122, 0x481220 }, { 30123, 0x4812F0 } };
			const auto found = targets::FindIDs(table, targets::kSE);
			CHECK(found[0] == 0x481220 && found[1] == 0x268BC0);
			const std::vector<Entry> missing{ { 18602, 0x268BC0 }, { 30122, 0 } };
			const auto none = targets::FindIDs(missing, targets::kSE);
			CHECK(none[0] == 0 && none[1] == 0x268BC0);
			CHECK((targets::FindIDs(std::vector<Entry>{}, targets::kSE) == std::array<std::uint64_t, 2>{}));
		}
		// the plugin's source: REL::ID appears only in ResolveAE, and ResolveAE runs only for Lookup::kID (AE)
		{
			const auto src = MainSource();
			CHECK(!src.empty());
			const auto begin = src.find("ResolveAE(const Target& a_target)");
			const auto end = src.find("\n\t}\n", begin);
			CHECK(begin != std::string::npos && end != std::string::npos);
			const auto body = begin != std::string::npos && end != std::string::npos ? src.substr(begin, end - begin) : std::string();
			CHECK(Count(src, "REL::ID(") == 2 && Count(body, "REL::ID(") == 2);
			CHECK(Count(src, "REL::ID ") == 0 && Count(src, "REL::ID{") == 0 && Count(src, "RELOCATION_ID") == 0 && Count(src, "REL::RelocationID") == 0);
			CHECK(Count(src, "ResolveAE(") == 2);
			CHECK(Count(src, "if (target.lookup == targets::Lookup::kID) {\n\t\t\tstd::tie(func, callee) = ResolveAE(target);") == 1);
		}
		// 1.1.0, the notice: LookupFormByID, LookupReferenceByHandle, DebugNotification, GetCurrentLocation,
		// BuildPlayerMarkerPath. AE IDs read from versionlib-1-7-104-0.bin, SE IDs = database.csv's id column (SE), VR =
		// its vr column minus the image base
		{
			using A = std::array<std::uint64_t, 5>;
			CHECK((targets::kAE.notice == A{ 14617, 12332, 52933, 19812, 40517 }));
			CHECK((targets::kSE.notice == A{ 14461, 12204, 52050, 19385, 39441 }));
			CHECK((targets::kVR.notice == A{ 0x1401A3F60 - kExe, 0x140143180 - kExe, 0x140908170 - kExe, 0x1402AABF0 - kExe, 0x1406C4D30 - kExe }));
			// the lookup: in order, a missing or zero entry is 0, never a throw
			const std::vector<Entry> table{ { 39441, 0x6A4540 }, { 12204, 0x1329D0 }, { 14461, 0x194230 }, { 52050, 0 }, { 30122, 0x481220 } };
			const auto found = targets::FindAll(table, targets::kSE.notice);
			CHECK((found == A{ 0x194230, 0x1329D0, 0, 0, 0x6A4540 }));
			CHECK((targets::FindAll(std::vector<Entry>{}, targets::kSE.notice) == A{}));
			// main.cpp: the notice's lookup is the table, never REL::ID (counted above: REL::ID( only in ResolveAE)
			const auto src = MainSource();
			CHECK(Count(src, "targets::FindAll(table, a_target.notice)") == 1);
			CHECK(Count(src, "dpncf::notice::Record(a_node);") == 1);
		}
		// Notice.cpp: nothing that ends the game on a missing ID: no REL::ID, and none of the CommonLib calls that go
		// through one (form and handle lookups, the extra list's locked GetByType, DebugNotification, the location calls)
		{
			const auto src = MainSource("Notice.cpp");
			CHECK(!src.empty());
			for (const auto bad : { "REL::ID", "RELOCATION_ID", "REL::Relocation", "LookupByID", "LookupByHandle(", "LookupReferenceByHandle(",
					 "GetByType", "HasType", "DebugNotification(", "GetCurrentLocation(", "GetLocation(", "GetWorldspace(", "GetDisplayFullName(",
					 "GetSingleton(" }) {
				if (Count(src, bad) != 0) {
					std::printf("Notice.cpp uses %s\n", bad);
				}
				CHECK(Count(src, bad) == 0);
			}
		}
	}

	// the VR offsets against the VR Address Library's database.csv ("id,sse,vr,status,name")
	void Database(const char* a_csv)
	{
		std::ifstream f(a_csv);
		CHECK(static_cast<bool>(f));
		std::map<std::uint64_t, std::uint64_t> vr;
		for (std::string line; std::getline(f, line);) {
			std::istringstream in(line);
			std::string        id, sse, addr;
			if (std::getline(in, id, ',') && std::getline(in, sse, ',') && std::getline(in, addr, ',') && !id.empty() &&
				std::isdigit(static_cast<unsigned char>(id[0])) && addr.starts_with("0x")) {
				vr[std::stoull(id)] = std::stoull(addr, nullptr, 16);
			}
		}
		for (std::size_t i = 0; i < targets::kSE.notice.size(); ++i) {
			const auto it = vr.find(targets::kSE.notice[i]);
			CHECK(it != vr.end() && it->second == kExe + targets::kVR.notice[i]);
		}
		std::printf("database.csv: %zu rows, the 5 notice rows checked\n", vr.size());
	}

	// the real code: AE 1.7.104 ID 30933 and SE 1.5.97 ID 30122, as read from the game exes
	void Real(const char* a_ae, const char* a_se)
	{
		using site::Kind;
		const auto ae = Load(a_ae);
		const auto se = Load(a_se);
		CHECK(ae.size() == 0x100);
		CHECK(se.size() == 0x100);
		if (ae.size() != 0x100 || se.size() != 0x100) {
			return;
		}
		// AE stock: exactly as 1.0.1, "applied: ID 30933 +0x64", node register r13
		{
			auto m = Game();
			m.regions[kFunc] = ae;
			const auto f = site::AtSite(m, kFunc + 0x60, kAECallBytes, kCallee);
			CHECK(f.kind == Kind::kStock && f.mov + 4 - kFunc == 0x64 && f.reg == 13);
			const auto s = site::Scan(m, kFunc, 0x100, kCallee);
			CHECK(s.kind == Kind::kStock && s.mov + 4 - kFunc == 0x64 && s.stock == 1);
			std::printf("AE 1.7.104 stock: applied: ID 30933 +0x%llX, node register r%d\n",
				static_cast<unsigned long long>(f.mov + 4 - kFunc), f.reg);
		}
		// AE with cetweaks' island at +0x64: chained there
		{
			auto m = Game();
			m.regions[kFunc] = ae;
			WriteCall(m.regions[kFunc], kFunc, 0x60, 0x49, 0x4D, kIsland);
			WriteIsland(m, kIsland, true, kCetHook);
			const auto f = site::AtSite(m, kFunc + 0x60, kAECallBytes, kCallee);
			CHECK(f.kind == Kind::kChain && f.mov + 4 - kFunc == 0x64 && f.reg == 13 && f.target == kIsland);
		}
		// SE 1.5.97 stock: the scan finds the one call at +0x66, node register r15
		constexpr std::uintptr_t kSEFunc = 0x140481220;
		constexpr std::uintptr_t kSECallee = 0x140268BC0;
		{
			auto m = Game();
			m.regions[kSEFunc] = se;
			const auto s = site::Scan(m, kSEFunc, 0x100, kSECallee);
			CHECK(s.kind == Kind::kStock && s.mov + 4 - kSEFunc == 0x66 && s.reg == 15 && s.stock == 1);
			std::printf("SE 1.5.97 stock: applied: ID 30122 +0x%llX, node register r%d\n",
				static_cast<unsigned long long>(s.mov + 4 - kSEFunc), s.reg);
		}
		// SE with the same call redirected into cetweaks.dll through an island: the scan chains there
		{
			auto m = Game();
			m.regions[kSEFunc] = se;
			WriteCall(m.regions[kSEFunc], kSEFunc, 0x62, 0x49, 0x4F, kIsland);
			WriteIsland(m, kIsland, true, kCetHook);
			const auto s = site::Scan(m, kSEFunc, 0x100, kSECallee);
			CHECK(s.kind == Kind::kChain && s.mov + 4 - kSEFunc == 0x66 && s.reg == 15 && s.chained == 1 && s.stock == 0);
		}
		// VR 1.4.15 (no VR exe here, so SE's code): the same function at VR's fixed offsets only moves the call's rel32;
		// re-encoded for VR's addresses the scan finds it, SE's own rel32 at VR's address is refused
		{
			constexpr std::uintptr_t kVRFunc = kExe + targets::kVR.expandNodeOffset;
			constexpr std::uintptr_t kVRCallee = kExe + targets::kVR.collectDoorsOffset;
			auto m = Game();
			m.regions[kVRFunc] = se;
			CHECK(site::Scan(m, kVRFunc, 0x100, kVRCallee).kind == Kind::kNone);
			WriteCall(m.regions[kVRFunc], kVRFunc, 0x62, 0x49, 0x4F, kVRCallee);
			const auto s = site::Scan(m, kVRFunc, 0x100, kVRCallee);
			CHECK(s.kind == Kind::kStock && s.mov + 4 - kVRFunc == 0x66 && s.reg == 15 && s.stock == 1);
		}
		// SE with the call redirected into another plugin: nothing patched
		{
			auto m = Game();
			m.regions[kSEFunc] = se;
			WriteCall(m.regions[kSEFunc], kSEFunc, 0x62, 0x49, 0x4F, kIsland);
			WriteIsland(m, kIsland, true, kOther + 0x10);
			const auto s = site::Scan(m, kSEFunc, 0x100, kSECallee);
			CHECK(s.kind == Kind::kNone && s.stock == 0 && s.chained == 0);
		}
	}
}

int main(int argc, char** argv)
{
	Synthetic();
	Targets();
	if (argc >= 3) {
		Real(argv[1], argv[2]);
		if (argc >= 4) {
			Database(argv[3]);
		}
	} else {
		std::printf("no game bytes given: the checks against the real code were skipped\n");
	}
	std::printf("%d passed, %d failed\n", g_passed, g_failed);
	return g_failed ? 1 : 0;
}
