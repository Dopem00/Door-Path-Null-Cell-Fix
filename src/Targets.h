// Door Path Null Cell Fix - SPDX-License-Identifier: GPL-3.0-or-later (see LICENSE and NOTICE)
#pragma once
#include <array>
#include <cstddef>
#include <cstdint>
#include <string_view>

// Where the two functions come from on each runtime. Kept free of the game and of CommonLib, so tests/site_test.cpp can
// check it.
//
// 1.0.3: CommonLib's REL::ID ends the game with a message box when an ID is not in the address library. On VR that was
// every start: 30122 and 18602 are not in the VR Address Library's shipped database.csv (only in its addrlib.csv source
// table), so 1.0.0 to 1.0.2 stopped SkyrimVR with "Failed to find the id within the address library: 30122". Now:
// - AE: REL::ID, as before (both IDs are in every AE address library);
// - SE: the IDs through REL::Offset2ID, which does not fail on a missing ID; a missing ID or file is one log line;
// - VR: fixed offsets from the image base (from addrlib.csv: VR 0x1404911C0 = SE 0x140481220 = ID 30122, VR
//   0x14027A190 = SE 0x140268BC0 = ID 18602), on VR 1.4.15.0 only (VR has one build). A wrong offset can only mean
//   "not applied" plus the dump: the scan proves the call and its target.

namespace targets
{
	enum class Lookup
	{
		kID,         // REL::ID: ends the game on a missing ID; only for IDs every address library of the runtime has
		kOffset2ID,  // looked up in REL::Offset2ID; a missing ID is "not applied"
		kFixed,      // fixed offsets from the image base, for one game version only
	};

	struct Target
	{
		std::string_view runtime;
		Lookup           lookup;
		std::uint64_t    expandNodeID;
		std::uint64_t    collectDoorsID;
		std::uint64_t    expandNodeOffset;    // kFixed only
		std::uint64_t    collectDoorsOffset;  // kFixed only
		std::size_t      callOffset;          // expected offset of the call; 0 = scan
		bool             tested;
	};

	// AE (1.6.x / 1.7.x) IDs and the 1.7.104 call offset
	inline constexpr Target kAE{ "AE", Lookup::kID, 30933, 19071, 0, 0, 0x64, true };
	// SE 1.5.97 IDs
	inline constexpr Target kSE{ "SE", Lookup::kOffset2ID, 30122, 18602, 0, 0, 0, false };
	// VR 1.4.15: the same functions as SE's 30122 / 18602, at fixed offsets
	inline constexpr Target kVR{ "VR", Lookup::kFixed, 30122, 18602, 0x4911C0, 0x27A190, 0, false };
	inline constexpr std::array<std::uint16_t, 4> kVRVersion{ 1, 4, 15, 0 };

	inline constexpr const Target& For(bool a_vr, bool a_ae)
	{
		return a_vr ? kVR : a_ae ? kAE : kSE;
	}

	// the offsets of {expandNode, collectDoors} in an (id, offset) table such as REL::Offset2ID; 0 = not in the table.
	// Reading such a table never fails on a missing ID, REL::ID does.
	template <class Table>
	std::array<std::uint64_t, 2> FindIDs(const Table& a_table, const Target& a_target)
	{
		std::array<std::uint64_t, 2> found{};
		for (const auto& entry : a_table) {
			if (entry.offset == 0) {
				continue;
			}
			if (entry.id == a_target.expandNodeID) {
				found[0] = entry.offset;
			} else if (entry.id == a_target.collectDoorsID) {
				found[1] = entry.offset;
			}
		}
		return found;
	}
}
