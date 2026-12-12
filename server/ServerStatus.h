/*
 * ServerStatus.h, part of VCMI engine
 *
 * Authors: listed in file AUTHORS in main folder
 *
 * License: GNU General Public License v2.0 or later
 * Full text of license available in license.txt file, in main folder
 *
 */
#pragma once

#include "../lib/constants/EntityIdentifiers.h"

/// State of the game that a dedicated server publishes for tools outside of the game, e.g. a web page
struct ServerStatus
{
	/// What the game waits for a human player to do
	enum class Wait
	{
		NONE,
		TURN, ///< the player makes their turn
		BATTLE, ///< a unit of the player must act in a battle
	};

	struct Player
	{
		PlayerColor color;
		std::string name;
		bool human = false;
		bool online = false; ///< a connected client controls the player
		bool makingTurn = false;
		Wait wait = Wait::NONE;
		int64_t waitingSince = 0; ///< seconds since the epoch, 0 if the game does not wait for the player

		bool operator==(const Player &) const = default;
	};

	struct Battle
	{
		PlayerColor attacker;
		PlayerColor defender; ///< neutral for a battle against monsters

		bool operator==(const Battle &) const = default;
	};

	int day = 0;
	std::vector<Player> players; ///< players in game
	std::vector<Battle> battles;

	bool operator==(const ServerStatus &) const = default;
};

using ServerStatusListener = std::function<void(const ServerStatus &)>;
