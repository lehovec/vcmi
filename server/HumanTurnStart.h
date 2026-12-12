/*
 * HumanTurnStart.h, part of VCMI engine
 *
 * Authors: listed in file AUTHORS in main folder
 *
 * License: GNU General Public License v2.0 or later
 * Full text of license available in license.txt file, in main folder
 *
 */
#pragma once

#include "../lib/constants/EntityIdentifiers.h"

/// Something that waits for a human player: their turn, also when it is resumed from a save, or a battle they were drawn into
struct HumanTurnStart
{
	enum class Event
	{
		TURN, ///< turn of the player started
		BATTLE, ///< another player attacked the player
		BATTLE_MOVE, ///< battle waits for the first move of the attacked player, after the attacker moved
		REMINDER, ///< the game still waits for the player, see CGameHandler::turnReminderInterval
	};

	Event event = Event::TURN;
	PlayerColor player;
	std::string name;
	int day = 0;
	bool online = false; ///< a connected client controls the player
	std::string topic; ///< notification topic of the player, see CGameHandler::notificationTopic
	std::string opponent; ///< name of the attacker for a battle, whole hours the game has waited for a reminder
};

/// Notifies players outside of the game, e.g. by a command that the dedicated server runs
using HumanTurnStartListener = std::function<void(const HumanTurnStart &)>;
