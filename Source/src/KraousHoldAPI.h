// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Kraous
// This ONE file is under the MIT License (below), so that any plugin may copy it. The rest of the Kraous Hold source is
// GPL-3.0-or-later.
//
// Permission is hereby granted, free of charge, to any person obtaining a copy of this software and associated documentation
// files (the "Software"), to deal in the Software without restriction, including without limitation the rights to use, copy,
// modify, merge, publish, distribute, sublicense, and/or sell copies of the Software, and to permit persons to whom the
// Software is furnished to do so, subject to the following conditions:
//
// The above copyright notice and this permission notice shall be included in all copies or substantial portions of the Software.
//
// THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO THE
// WARRANTIES OF MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE AUTHORS OR
// COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE,
// ARISING FROM, OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE SOFTWARE.
//
// Kraous Hold - public message API (v1). Copy this one file into another plugin to react to the Hold.
//
// The Kraous Hold DLL broadcasts SKSE messages from sender "KraousHold". To listen (at SKSE's kPostLoad):
//
//     SKSE::GetMessagingInterface()->RegisterListener(KraousHoldAPI::kSender, [](SKSE::MessagingInterface::Message* m) {
//         if (!m || !m->data || m->dataLen < sizeof(KraousHoldAPI::Message)) return;
//         const auto* msg = static_cast<const KraousHoldAPI::Message*>(m->data);
//         switch (m->type) { case KraousHoldAPI::kSummon: ...; }
//     });
//
// If Kraous Hold is not installed nothing ever arrives. Messages are sent from inside an SKSE task or a game callback: in the
// running game that is not always the thread your plugin was loaded on, so do not test for a thread id.
// FROZEN once Kraous Hold 1.0 ships: message numbers, enum values and the first 16 bytes of Message never change.
// New fields may only use `reserved`; new messages only get new numbers.
#pragma once

#include <cstdint>

namespace KraousHoldAPI
{
	inline constexpr const char*   kSender = "KraousHold";
	inline constexpr std::uint32_t kApiVersion = 1;

	enum MessageType : std::uint32_t
	{
		kLedgerRead = 1,  // Kraous's Ledger read, Call the Hold learned (once per save)
		kSummon = 2,      // the Echo of the Hold appeared.   a = summons used today (1..), b = summons allowed per day
		kDismiss = 3,     // the Echo vanished
		kOpen = 4,        // a doorway was opened.            source = which doorway
		kPlace = 5,       // a strongbox / urn was placed.    source = which
		kPackUp = 6,      // a strongbox / urn was packed up. source = which
		kUnburden = 7,    // autosort ran.                    source = where from, a = items moved, b = stacks moved
		kRackSwap = 8,    // an outfit swap finished.         a = rack number (1..30), b = pieces put on
		kCraftLoan = 9    // a crafting loan started.         a = Station, b = items lent
	};

	enum class Source : std::uint32_t
	{
		kNone = 0,       // the config window, or not known
		kEcho = 1,       // Echo of the Hold (the summoned chest)
		kStrongbox = 2,  // Kraous's Strongbox
		kUrn = 3         // Alms Urn of the Hold
	};

	enum class Station : std::uint32_t
	{
		kOther = 0,
		kForge = 1,
		kSharpeningWheel = 2,
		kArmorTable = 3,
		kSmelter = 4,
		kTanningRack = 5,
		kCooking = 6,
		kAlchemy = 7,
		kEnchanting = 8,
		kCarpenter = 9,  // Hearthfire workbench / drafting table
		kOven = 10
	};

	struct Message
	{
		std::uint32_t apiVersion{ kApiVersion };  // 00
		std::uint32_t source{ 0 };                // 04 - Source
		std::uint32_t a{ 0 };                     // 08 - see MessageType
		std::uint32_t b{ 0 };                     // 0C - see MessageType
		std::uint32_t refFormID{ 0 };             // 10 - the doorway reference (0 if none)
		std::uint32_t reserved[3]{ 0, 0, 0 };     // 14
	};
	static_assert(sizeof(Message) == 0x20);
}
