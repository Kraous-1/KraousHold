// SPDX-License-Identifier: GPL-3.0-or-later
// Kraous Hold SKSE plugin (KraousHold.dll). Copyright (C) 2026 Kraous
//
// This program is free software: you can redistribute it and/or modify it under the terms of the GNU General Public License
// as published by the Free Software Foundation, either version 3 of the License, or (at your option) any later version.
//
// This program is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty
// of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the GNU General Public License for more details.
//
// You should have received a copy of the GNU General Public License along with this program (the file LICENSE).
// If not, see <https://www.gnu.org/licenses/>.
//
// Kraous Hold - the sorting rule for ONE item (v0.6.0, release 1.3): how many ordinary and how many enchanted copies Autosort moves.
// Plain C++ with no game types, so the desk test can run it (tools\code_batch_v060\desk\sort_rule_test.cpp tries every small
// case against the rule written a second way). KHVault.h Autosort does the counting and the moving.
//
// The copies of an item on the player are ORDINARY or ENCHANTED (KHVault.h decides which; while the Enchanted vault is not in
// use every copy is ordinary). Of each kind:
//   Total   = every copy, worn ones too
//   Movable = plain copies + copies with their own data that are not worn, not quest copies and not protected favourites
// Whether a kind is sorted at all is the caller's (the category's Autosort tick, an exception).
//   With a SHARED keep (a keep group's number, or the item's own "keep on you" number): that many copies of the item stay in
//   all, whatever their kind, and ordinary copies go first - so an enchanted copy is the one that is kept.
//   Without one: each kind keeps its own category's "keep" number.
// A copy that cannot move (worn, a protected favourite) still counts as kept; that is meant.
// With nothing enchanted this is the formula of release 1.2: min(movable, total - keep), never below 0.
#pragma once

#include <algorithm>
#include <optional>

namespace KH::SortRule
{
	struct Counts
	{
		int ordinaryTotal{ 0 };
		int ordinaryMovable{ 0 };
		int enchantedTotal{ 0 };
		int enchantedMovable{ 0 };
	};

	struct Want   // how many copies to move
	{
		int ordinary{ 0 };
		int enchanted{ 0 };
	};

	[[nodiscard]] constexpr Want Split(const Counts& a_have, bool a_sortOrdinary, bool a_sortEnchanted, std::optional<int> a_sharedKeep, int a_keepOrdinary,
		int a_keepEnchanted)
	{
		Want w;
		if (a_sharedKeep) {
			const int total = a_have.ordinaryTotal + a_have.enchantedTotal;
			if (a_sortOrdinary) w.ordinary = (std::max)(0, (std::min)(a_have.ordinaryMovable, total - *a_sharedKeep));
			if (a_sortEnchanted) w.enchanted = (std::max)(0, (std::min)(a_have.enchantedMovable, total - w.ordinary - *a_sharedKeep));
		} else {
			if (a_sortOrdinary) w.ordinary = (std::max)(0, (std::min)(a_have.ordinaryMovable, a_have.ordinaryTotal - a_keepOrdinary));
			if (a_sortEnchanted) w.enchanted = (std::max)(0, (std::min)(a_have.enchantedMovable, a_have.enchantedTotal - a_keepEnchanted));
		}
		return w;
	}

	// the rule's two promises, checked by the compiler as well
	static_assert(Split(Counts{ 3, 3, 0, 0 }, true, false, std::nullopt, 1, 0).ordinary == 2);                 // release 1.2: min(3, 3 - 1)
	static_assert(Split(Counts{ 2, 2, 1, 1 }, true, true, std::optional<int>(1), 0, 0).enchanted == 0);        // shared keep 1: the enchanted copy stays
}
