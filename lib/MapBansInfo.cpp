/*
 * MapBansInfo.cpp, part of VCMI engine
 *
 * Authors: listed in file AUTHORS in main folder
 *
 * License: GNU General Public License v2.0 or later
 * Full text of license available in license.txt file, in main folder
 *
 */

#include "StdInc.h"
#include "MapBansInfo.h"

#include "CSkillHandler.h"
#include "GameLibrary.h"
#include "entities/artifact/CArtHandler.h"
#include "entities/hero/CHeroHandler.h"
#include "json/JsonNode.h"
#include "modding/IdentifierStorage.h"
#include "modding/ModScope.h"
#include "spells/CSpellHandler.h"

namespace
{
template<typename Identifier>
void keepAllowed(std::set<Identifier> & banned, const std::set<Identifier> & allowed)
{
	std::erase_if(banned, [&allowed](const Identifier & id){ return !allowed.contains(id); });
}

template<typename Identifier>
JsonNode identifiersToJson(const std::set<Identifier> & banned)
{
	JsonNode result;
	result.setType(JsonNode::JsonType::DATA_VECTOR);
	for(const auto & id : banned)
		result.Vector().emplace_back(Identifier::encode(id.getNum()));
	return result;
}

template<typename Identifier>
void identifiersFromJson(std::set<Identifier> & banned, const JsonNode & node, const std::string & type)
{
	for(const auto & entry : node.Vector())
	{
		auto id = LIBRARY->identifiers()->getIdentifier(ModScope::scopeGame(), type, entry.String(), true);
		if(id)
			banned.insert(Identifier(*id));
		else
			logMod->warn("Unknown %s '%s' in banned map entities", type, entry.String());
	}
}
}

bool MapBansInfo::empty() const
{
	return artifacts.empty() && spells.empty() && skills.empty() && heroes.empty();
}

void MapBansInfo::removeInvalid()
{
	keepAllowed(artifacts, LIBRARY->arth->getDefaultAllowed());
	keepAllowed(spells, LIBRARY->spellh->getDefaultAllowed());
	keepAllowed(skills, LIBRARY->skillh->getDefaultAllowed());
	keepAllowed(heroes, LIBRARY->heroh->getDefaultAllowed());
}

JsonNode MapBansInfo::toJson() const
{
	JsonNode result;
	result["artifacts"] = identifiersToJson(artifacts);
	result["spells"] = identifiersToJson(spells);
	result["skills"] = identifiersToJson(skills);
	result["heroes"] = identifiersToJson(heroes);
	return result;
}

MapBansInfo MapBansInfo::fromJson(const JsonNode & node)
{
	MapBansInfo result;
	identifiersFromJson(result.artifacts, node["artifacts"], "artifact");
	identifiersFromJson(result.spells, node["spells"], "spell");
	identifiersFromJson(result.skills, node["skills"], "skill");
	identifiersFromJson(result.heroes, node["heroes"], "hero");
	return result;
}
