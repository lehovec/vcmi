/*
 * WaitingPlayersTest.cpp, part of VCMI engine
 *
 * Authors: listed in file AUTHORS in main folder
 *
 * License: GNU General Public License v2.0 or later
 * Full text of license available in license.txt file, in main folder
 *
 */
#include "StdInc.h"

#include "battles/BattleTestFixture.h"

#include "../../lib/CPlayerState.h"
#include "../../lib/CStack.h"
#include "../../lib/gameState/CGameState.h"
#include "../../lib/mapObjects/CGHeroInstance.h"
#include "../../server/CGameHandler.h"
#include "../../server/processors/TurnOrderProcessor.h"

namespace
{
constexpr int pikeman = 0; // speed 4
constexpr int angel = 12; // speed 12
}

/// The status of the game that a dedicated server publishes, and the reminders of the players that the game waits for
class WaitingPlayersTest : public BattleTestFixture
{
public:
	std::vector<HumanTurnStart> notifications;
	std::vector<ServerStatus> statuses;
	std::chrono::system_clock::time_point now = std::chrono::system_clock::from_time_t(1'800'000'000);

	void listen()
	{
		gameHandler->humanTurnStartListener = [this](const HumanTurnStart & notification)
		{
			notifications.push_back(notification);
		};
		gameHandler->serverStatusListener = [this](const ServerStatus & status)
		{
			statuses.push_back(status);
		};
		gameHandler->clock = [this]()
		{
			return now;
		};
		gameHandler->turnReminderInterval = std::chrono::hours(2);
	}

	/// The attacker moves first, after which the battle waits for the defender
	void startBattleWaitingForDefender()
	{
		startGame();
		attackerSideHero->setCreature(SlotID(0), CreatureID(angel), 1);
		defenderSideHero->setCreature(SlotID(0), CreatureID(pikeman), 1);
		listen();
		startBattle();
		beginCombat();
		ASSERT_TRUE(defend(armyStack(BattleSide::ATTACKER)));
		notifications.clear();
	}

	const CStack * armyStack(BattleSide side) const
	{
		for(const auto & unit : battle()->stacks)
			if(unit->unitSide() == side && unit->unitSlot() == SlotID(0))
				return unit.get();
		return nullptr;
	}

	void passTime(std::chrono::minutes duration)
	{
		now += duration;
		gameHandler->tick(CGameHandler::statusIntervalMs);
	}

	std::vector<HumanTurnStart> reminders() const
	{
		std::vector<HumanTurnStart> result;
		for(const auto & notification : notifications)
			if(notification.event == HumanTurnStart::Event::REMINDER)
				result.push_back(notification);
		return result;
	}

	static const ServerStatus::Player & statusOf(const ServerStatus & status, PlayerColor color)
	{
		const auto player = std::ranges::find(status.players, color, &ServerStatus::Player::color);
		if(player == status.players.end())
			throw std::runtime_error("No player " + color.toString() + " in the status");
		return *player;
	}
};

TEST_F(WaitingPlayersTest, playerWhoseUnitMustActInBattleIsRemindedEveryInterval)
{
	startBattleWaitingForDefender();
	const auto waitStart = now;

	passTime(std::chrono::minutes(0));
	passTime(std::chrono::minutes(119));
	EXPECT_TRUE(reminders().empty());

	passTime(std::chrono::minutes(1));
	ASSERT_EQ(reminders().size(), 1u);
	EXPECT_EQ(reminders()[0].player, PlayerColor(1));
	EXPECT_EQ(reminders()[0].opponent, "2"); // hours of waiting

	passTime(std::chrono::minutes(119));
	EXPECT_EQ(reminders().size(), 1u);
	passTime(std::chrono::minutes(1));
	ASSERT_EQ(reminders().size(), 2u);
	EXPECT_EQ(reminders()[1].opponent, "4");

	ASSERT_FALSE(statuses.empty());
	EXPECT_EQ(statusOf(statuses.back(), PlayerColor(1)).wait, ServerStatus::Wait::BATTLE);
	EXPECT_EQ(statusOf(statuses.back(), PlayerColor(1)).waitingSince, std::chrono::system_clock::to_time_t(waitStart));
	EXPECT_EQ(statusOf(statuses.back(), PlayerColor(0)).wait, ServerStatus::Wait::NONE);
}

TEST_F(WaitingPlayersTest, reminderTimeStartsAgainWhenTheGameWaitsForAnotherPlayer)
{
	startBattleWaitingForDefender();
	passTime(std::chrono::minutes(90));

	// the defender acts, the attacker is next
	ASSERT_TRUE(defend(armyStack(BattleSide::DEFENDER)));
	passTime(std::chrono::minutes(0));
	passTime(std::chrono::minutes(60));
	EXPECT_TRUE(reminders().empty());

	passTime(std::chrono::minutes(60));
	ASSERT_EQ(reminders().size(), 1u);
	EXPECT_EQ(reminders()[0].player, PlayerColor(0));
}

TEST_F(WaitingPlayersTest, statusIsPublishedOnlyWhenItChanges)
{
	startBattleWaitingForDefender();
	passTime(std::chrono::minutes(1));
	ASSERT_EQ(statuses.size(), 1u);
	ASSERT_EQ(statuses[0].battles.size(), 1u);
	EXPECT_EQ(statuses[0].battles[0].attacker, PlayerColor(0));
	EXPECT_EQ(statuses[0].battles[0].defender, PlayerColor(1));

	passTime(std::chrono::minutes(1));
	EXPECT_EQ(statuses.size(), 1u);

	ASSERT_TRUE(defend(armyStack(BattleSide::DEFENDER)));
	passTime(std::chrono::minutes(1));
	ASSERT_EQ(statuses.size(), 2u);
	EXPECT_EQ(statusOf(statuses[1], PlayerColor(0)).wait, ServerStatus::Wait::BATTLE);
}

TEST_F(WaitingPlayersTest, computerPlayerIsNotReminded)
{
	startBattleWaitingForDefender();
	gameState()->players.at(PlayerColor(1)).human = false;

	passTime(std::chrono::minutes(0));
	passTime(std::chrono::minutes(240));
	EXPECT_TRUE(reminders().empty());
	ASSERT_FALSE(statuses.empty());
	EXPECT_EQ(statusOf(statuses.back(), PlayerColor(1)).wait, ServerStatus::Wait::NONE);
}

TEST_F(WaitingPlayersTest, playerMakingTurnIsRemindedFromTheStartOfTheTurn)
{
	startGame();
	listen();
	const auto turnStart = now;
	// the fixture skips the initialization of the game handler, which puts the players in the turn order
	for(const auto & player : gameState()->players)
		gameHandler->turnOrder->addPlayer(player.first);
	gameHandler->start(false);
	ASSERT_FALSE(notifications.empty());
	EXPECT_EQ(notifications[0].event, HumanTurnStart::Event::TURN);
	const auto player = notifications[0].player;
	notifications.clear();

	// the status is first checked a while after the turn started
	passTime(std::chrono::minutes(30));
	ASSERT_FALSE(statuses.empty());
	EXPECT_EQ(statusOf(statuses.back(), player).wait, ServerStatus::Wait::TURN);
	EXPECT_EQ(statusOf(statuses.back(), player).waitingSince, std::chrono::system_clock::to_time_t(turnStart));

	passTime(std::chrono::minutes(90));
	ASSERT_EQ(reminders().size(), 1u);
	EXPECT_EQ(reminders()[0].player, player);
}
