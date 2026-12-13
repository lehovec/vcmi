/*
 * MapBansTest.cpp, part of VCMI engine
 *
 * Authors: listed in file AUTHORS in main folder
 *
 * License: GNU General Public License v2.0 or later
 * Full text of license available in license.txt file, in main folder
 *
 */
#include "StdInc.h"

#include "GameLibrary.h"
#include "IGameSettings.h"
#include "MapBansInfo.h"
#include "callback/EditorCallback.h"
#include "json/JsonNode.h"
#include "mapping/CMap.h"
#include "modding/IdentifierStorage.h"
#include "modding/ModScope.h"

namespace
{
int32_t idOf(const std::string & type, const std::string & name)
{
	return LIBRARY->identifiers()->getIdentifier(ModScope::scopeGame(), type, name).value();
}

JsonNode listOf(std::initializer_list<std::string> names)
{
	JsonNode result;
	for(const auto & name : names)
		result.Vector().emplace_back(name);
	return result;
}
}

TEST(MapBansTest, bannedEntitiesOfSettingsAreRemovedFromAllowedOnes)
{
	EditorCallback cb(nullptr);
	CMap map(&cb);
	cb.setMap(&map);

	const ArtifactID wings(idOf("artifact", "angelWings"));
	const ArtifactID boots(idOf("artifact", "bootsOfLevitation"));
	const SpellID fly(idOf("spell", "fly"));
	const SecondarySkill logistics(idOf("skill", "logistics"));
	ASSERT_TRUE(map.allowedArtifact.count(wings));
	ASSERT_TRUE(map.allowedSpells.count(fly));
	ASSERT_TRUE(map.allowedAbilities.count(logistics));

	map.overrideGameSetting(EGameSettings::MAP_BANS_ARTIFACTS, listOf({"angelWings", "noSuchArtifact"}));
	map.overrideGameSetting(EGameSettings::MAP_BANS_SPELLS, listOf({"fly"}));
	map.overrideGameSetting(EGameSettings::MAP_BANS_SKILLS, listOf({"logistics"}));
	map.banEntitiesOfSettings(map.getSettings());

	EXPECT_FALSE(map.allowedArtifact.count(wings));
	EXPECT_TRUE(map.allowedArtifact.count(boots)) << "only the listed artifacts are banned";
	EXPECT_FALSE(map.allowedSpells.count(fly));
	EXPECT_FALSE(map.allowedAbilities.count(logistics));
}

TEST(MapBansTest, noBansByDefault)
{
	EditorCallback cb(nullptr);
	CMap map(&cb);
	cb.setMap(&map);

	const auto artifacts = map.allowedArtifact;
	const auto spells = map.allowedSpells;
	map.banEntitiesOfSettings(map.getSettings());

	EXPECT_EQ(map.allowedArtifact, artifacts);
	EXPECT_EQ(map.allowedSpells, spells);
}

TEST(MapBansTest, lobbyBansAreRemovedFromAllowedOnes)
{
	EditorCallback cb(nullptr);
	CMap map(&cb);
	cb.setMap(&map);

	MapBansInfo bans;
	bans.artifacts.insert(ArtifactID(idOf("artifact", "angelWings")));
	bans.spells.insert(SpellID(idOf("spell", "dimensionDoor")));
	bans.heroes.insert(HeroTypeID(idOf("hero", "orrin")));
	map.banEntities(bans);

	EXPECT_FALSE(map.allowedArtifact.count(ArtifactID(idOf("artifact", "angelWings"))));
	EXPECT_TRUE(map.allowedArtifact.count(ArtifactID(idOf("artifact", "bootsOfLevitation"))));
	EXPECT_FALSE(map.allowedSpells.count(SpellID(idOf("spell", "dimensionDoor"))));
	EXPECT_FALSE(map.allowedHeroes.count(HeroTypeID(idOf("hero", "orrin"))));
}

TEST(MapBansTest, lobbyBansDropInvalidEntriesAndSurviveJson)
{
	MapBansInfo bans;
	bans.artifacts.insert(ArtifactID(idOf("artifact", "angelWings")));
	bans.skills.insert(SecondarySkill(idOf("skill", "logistics")));
	// combined artifacts are never allowed on a map, numbers out of range are no entities at all
	bans.artifacts.insert(ArtifactID(idOf("artifact", "angelicAlliance")));
	bans.spells.insert(SpellID(100000));

	bans.removeInvalid();
	EXPECT_EQ(MapBansInfo::fromJson(bans.toJson()), bans);
	EXPECT_EQ(bans.artifacts, std::set<ArtifactID>{ArtifactID(idOf("artifact", "angelWings"))});
	EXPECT_TRUE(bans.spells.empty());
	EXPECT_EQ(bans.skills.size(), 1);
}
