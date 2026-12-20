// Door Path Null Cell Fix - SPDX-License-Identifier: GPL-3.0-or-later (see LICENSE and NOTICE)
#pragma once
// 1.1.0: which door the fix stepped in for. OnNullCell calls Record() each time a null cell is skipped; the door, its
// place, its linked door, the plugins and who searched go to the log, with an on-screen notice once per door per game
// session (DoorPathNullCellFix.ini).

namespace dpncf::notice
{
	// a_functions (0 = not found, that detail is off): the game's TESForm::LookupFormByID, LookupReferenceByHandle,
	// DebugNotification, TESObjectREFR::GetCurrentLocation and the start of PlayerCharacter::BuildPlayerMarkerPath.
	// Called once on the main thread.
	void Init(const std::array<std::uintptr_t, 5>& a_functions);

	// from OnNullCell, on the thread that ran the door search: a_node = the search node whose cell is null. Reads only
	// plain fields (guarded) and queues the rest for the main thread. Never throws.
	void Record(std::uintptr_t a_node) noexcept;

	// one log line per door with the times a null cell behind it was skipped (on new game, load and save)
	void LogCounts();
}
