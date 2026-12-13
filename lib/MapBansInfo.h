/*
 * MapBansInfo.h, part of VCMI engine
 *
 * Authors: listed in file AUTHORS in main folder
 *
 * License: GNU General Public License v2.0 or later
 * Full text of license available in license.txt file, in main folder
 *
 */

#pragma once

#include "constants/EntityIdentifiers.h"

class JsonNode;

/// Artifacts, spells, secondary skills and heroes that the host of a game bans in the lobby.
/// Like the bans of game settings, they never come from a random source of the map
struct DLL_LINKAGE MapBansInfo
{
	std::set<ArtifactID> artifacts;
	std::set<SpellID> spells;
	std::set<SecondarySkill> skills;
	std::set<HeroTypeID> heroes;

	bool empty() const;

	/// Drops entries that are no entities of the loaded game or that no map could allow anyway
	void removeInvalid();

	/// Lists of identifiers by category, as stored in settings and mods
	JsonNode toJson() const;
	/// Reads lists of identifiers by category, unknown identifiers are skipped with a warning
	static MapBansInfo fromJson(const JsonNode & node);

	bool operator == (const MapBansInfo & other) const = default;

	template <typename Handler>
	void serialize(Handler &h)
	{
		h & artifacts;
		h & spells;
		h & skills;
		h & heroes;
	}
};
