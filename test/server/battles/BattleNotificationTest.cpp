/*
 * BattleNotificationTest.cpp, part of VCMI engine
 *
 * Authors: listed in file AUTHORS in main folder
 *
 * License: GNU General Public License v2.0 or later
 * Full text of license available in license.txt file, in main folder
 *
 */
#include "StdInc.h"

#include "BattleTestFixture.h"

#include "../../../lib/CPlayerState.h"
#include "../../../lib/CStack.h"
#include "../../../lib/gameState/CGameState.h"
#include "../../../lib/mapObjects/CGHeroInstance.h"
#include "../../../server/CGameHandler.h"

namespace
{
constexpr int pikeman = 0; // speed 4
constexpr int angel = 12; // speed 12
}

/// A player attacked while away learns when the battle waits for them, see BattleFlowProcessor::onPlayerToMove
class BattleNotificationTest : public BattleTestFixture
{
public:
	std::vector<HumanTurnStart> notifications;

	/// Each hero brings a single stack, so the speed of the stacks decides who moves first
	void startBattleWithArmies(int attackerCreature, int defenderCreature)
	{
		startGame();
		attackerSideHero->setCreature(SlotID(0), CreatureID(attackerCreature), 1);
		defenderSideHero->setCreature(SlotID(0), CreatureID(defenderCreature), 1);
		gameHandler->humanTurnStartListener = [this](const HumanTurnStart & notification)
		{
			notifications.push_back(notification);
		};
		startBattle();
		beginCombat();
	}

	const CStack * armyStack(BattleSide side) const
	{
		for(const auto & unit : battle()->stacks)
			if(unit->unitSide() == side && unit->unitSlot() == SlotID(0))
				return unit.get();
		return nullptr;
	}
};

TEST_F(BattleNotificationTest, attackedPlayerIsNotifiedOnceWhenBattleFirstWaitsForThemAfterAttacker)
{
	startBattleWithArmies(angel, pikeman);
	const auto * attacker = armyStack(BattleSide::ATTACKER);
	const auto * defender = armyStack(BattleSide::DEFENDER);
	ASSERT_EQ(battle()->activeStack, attacker->unitId());
	EXPECT_TRUE(notifications.empty());

	ASSERT_TRUE(defend(attacker));
	ASSERT_EQ(battle()->activeStack, defender->unitId());
	ASSERT_EQ(notifications.size(), 1u);
	EXPECT_EQ(notifications[0].event, HumanTurnStart::Event::BATTLE_MOVE);
	EXPECT_EQ(notifications[0].player, PlayerColor(1));
	EXPECT_FALSE(notifications[0].opponent.empty());

	// next round
	ASSERT_TRUE(defend(defender));
	ASSERT_TRUE(defend(attacker));
	ASSERT_EQ(battle()->activeStack, defender->unitId());
	EXPECT_EQ(notifications.size(), 1u);
}

TEST_F(BattleNotificationTest, attackedPlayerWhoMovesFirstGetsOnlyTheNotificationOfBattleStart)
{
	startBattleWithArmies(pikeman, angel);
	const auto * attacker = armyStack(BattleSide::ATTACKER);
	const auto * defender = armyStack(BattleSide::DEFENDER);
	ASSERT_EQ(battle()->activeStack, defender->unitId());

	ASSERT_TRUE(defend(defender));
	ASSERT_TRUE(defend(attacker));
	ASSERT_EQ(battle()->activeStack, defender->unitId());
	EXPECT_TRUE(notifications.empty());
}

TEST_F(BattleNotificationTest, computerPlayerIsNotNotified)
{
	startBattleWithArmies(angel, pikeman);
	gameState()->players.at(PlayerColor(1)).human = false;

	ASSERT_TRUE(defend(armyStack(BattleSide::ATTACKER)));
	ASSERT_EQ(battle()->activeStack, armyStack(BattleSide::DEFENDER)->unitId());
	EXPECT_TRUE(notifications.empty());
}
