/*
 * ExtraOptionsTab.cpp, part of VCMI engine
 *
 * Authors: listed in file AUTHORS in main folder
 *
 * License: GNU General Public License v2.0 or later
 * Full text of license available in license.txt file, in main folder
 *
 */

#include "StdInc.h"
#include "ExtraOptionsTab.h"

#include "CSelectionBase.h"

#include "../CServerHandler.h"
#include "../GameEngine.h"
#include "../GameInstance.h"
#include "../gui/WindowHandler.h"
#include "render/IImage.h"
#include "render/IRenderHandler.h"
#include "../widgets/Buttons.h"
#include "../widgets/Images.h"
#include "../widgets/TextControls.h"
#include "../windows/GUIClasses.h"

#include "../../lib/CConfigHandler.h"
#include "../../lib/CSkillHandler.h"
#include "../../lib/GameLibrary.h"
#include "../../lib/MapBansInfo.h"
#include "../../lib/StartInfo.h"
#include "../../lib/entities/artifact/CArtifact.h"
#include "../../lib/entities/artifact/CArtHandler.h"
#include "../../lib/entities/hero/CHero.h"
#include "../../lib/entities/hero/CHeroHandler.h"
#include "../../lib/spells/CSpellHandler.h"
#include "../../lib/texts/CGeneralTextHandler.h"

namespace
{
enum BanCategory : size_t
{
	ARTIFACTS,
	SPELLS,
	SKILLS,
	HEROES,
	CATEGORIES_COUNT
};

const std::array<std::string, CATEGORIES_COUNT> banCategoryNames = { "artifacts", "spells", "skills", "heroes" };

template<typename Identifier>
std::vector<int32_t> toNumbers(const std::set<Identifier> & identifiers)
{
	std::vector<int32_t> result;
	for(const auto & id : identifiers)
		result.push_back(id.getNum());
	return result;
}

/// Entities of the category that a map may allow, i.e. that can be banned at all
std::vector<int32_t> bannableEntities(size_t category)
{
	switch(category)
	{
		case ARTIFACTS: return toNumbers(LIBRARY->arth->getDefaultAllowed());
		case SPELLS: return toNumbers(LIBRARY->spellh->getDefaultAllowed());
		case SKILLS: return toNumbers(LIBRARY->skillh->getDefaultAllowed());
		case HEROES: return toNumbers(LIBRARY->heroh->getDefaultAllowed());
	}
	return {};
}

std::vector<int32_t> bannedEntities(const MapBansInfo & bans, size_t category)
{
	switch(category)
	{
		case ARTIFACTS: return toNumbers(bans.artifacts);
		case SPELLS: return toNumbers(bans.spells);
		case SKILLS: return toNumbers(bans.skills);
		case HEROES: return toNumbers(bans.heroes);
	}
	return {};
}

void setBanned(MapBansInfo & bans, size_t category, int32_t id, bool banned)
{
	auto apply = [banned](auto & set, auto identifier)
	{
		if(banned)
			set.insert(identifier);
		else
			set.erase(identifier);
	};

	switch(category)
	{
		case ARTIFACTS: apply(bans.artifacts, ArtifactID(id)); break;
		case SPELLS: apply(bans.spells, SpellID(id)); break;
		case SKILLS: apply(bans.skills, SecondarySkill(id)); break;
		case HEROES: apply(bans.heroes, HeroTypeID(id)); break;
	}
}

std::string entityName(size_t category, int32_t id)
{
	switch(category)
	{
		case ARTIFACTS: return ArtifactID(id).toArtifact()->getNameTranslated();
		case SPELLS: return SpellID(id).toSpell()->getNameTranslated();
		case SKILLS: return SecondarySkill(id).toSkill()->getNameTranslated();
		case HEROES: return HeroTypeID(id).toHeroType()->getNameTranslated();
	}
	return {};
}

std::shared_ptr<IImage> entityImage(size_t category, int32_t id)
{
	std::shared_ptr<IImage> image;
	Point size(23, 23);
	switch(category)
	{
		case ARTIFACTS:
			image = ENGINE->renderHandler().loadImage(AnimationPath::builtin("Artifact"), ArtifactID(id).toArtifact()->getIconIndex(), 0, EImageBlitMode::OPAQUE);
			break;
		case SPELLS:
			image = ENGINE->renderHandler().loadImage(AnimationPath::builtin("SpellInt"), SpellID(id).toSpell()->getIconIndex() + 1, 0, EImageBlitMode::OPAQUE);
			size = Point(35, 23);
			break;
		case SKILLS:
			image = ENGINE->renderHandler().loadImage(AnimationPath::builtin("SECSK32"), SecondarySkill(id).toSkill()->getIconIndex(0), 0, EImageBlitMode::OPAQUE);
			break;
		case HEROES:
			image = ENGINE->renderHandler().loadImage(AnimationPath::builtin("PortraitsSmall"), HeroTypeID(id).toHeroType()->getIconIndex(), 0, EImageBlitMode::OPAQUE);
			size = Point(35, 23);
			break;
	}
	if(image)
		image->scaleTo(size, EScalingAlgorithm::NEAREST);
	return image;
}

/// Entities sorted by their translated name, as the lists of the lobby show them
std::vector<std::pair<int32_t, std::string>> namedEntities(size_t category, const std::vector<int32_t> & ids)
{
	std::vector<std::pair<int32_t, std::string>> result;
	for(auto id : ids)
		result.emplace_back(id, entityName(category, id));
	std::sort(result.begin(), result.end(), [](const auto & a, const auto & b){ return a.second < b.second; });
	return result;
}

bool canChangeBans()
{
	// bans only shape a new map, a savegame already has its map
	return !GAME->server().isGuest()
		&& SEL->screenType != ESelectionScreen::scenarioInfo
		&& SEL->getStartInfo()->mode != EStartMode::LOAD_GAME;
}

void sendBans(const MapBansInfo & bans)
{
	// the host gets the same bans for the next game it creates
	Settings entry = persistentStorage.write["startMapBans"];
	*entry.operator->() = bans.toJson();
	GAME->server().setMapBans(bans);
}
}

static void extendButtonHitArea(const std::shared_ptr<CToggleButton> & button, const std::shared_ptr<CLabel> & label)
{
	if(button && label)
		button->pos = button->pos.include(label->pos);
}

ExtraOptionsTab::ExtraOptionsTab()
	: OptionsTabBase(JsonPath::builtin("config/widgets/extraOptionsTab.json"))
{
	extendButtonHitArea(widget<CToggleButton>("buttonCheatAllowed"), widget<CLabel>("labelCheatAllowed"));
	extendButtonHitArea(widget<CToggleButton>("buttonUnlimitedReplay"), widget<CLabel>("labelUnlimitedReplay"));
	extendButtonHitArea(widget<CToggleButton>("buttonRecordGame"), widget<CLabel>("labelRecordGame"));

	if(auto textureCampaignOverdraw = widget<CFilledTexture>("textureCampaignOverdraw"))
		textureCampaignOverdraw->disable();

	createBanRows();
}

void ExtraOptionsTab::createBanRows()
{
	OBJECT_CONSTRUCTION;

	const auto & texts = *LIBRARY->generaltexth;
	labelBansTitle = std::make_shared<CLabel>(222, 222, FONT_MEDIUM, ETextAlignment::CENTER, Colors::YELLOW, texts.translate("vcmi.lobby.mapBans.title"));
	labelBansHelp = std::make_shared<CMultiLineLabel>(Rect(40, 236, 360, 40), FONT_SMALL, ETextAlignment::CENTER, Colors::WHITE, texts.translate("vcmi.lobby.mapBans.help"));

	for(size_t category = 0; category < CATEGORIES_COUNT; ++category)
	{
		const int y = 290 + static_cast<int>(category) * 72;
		BanRow row;
		row.title = std::make_shared<CLabel>(40, y + 8, FONT_SMALL, ETextAlignment::CENTERLEFT, Colors::YELLOW, "");
		row.names = std::make_shared<CMultiLineLabel>(Rect(40, y + 24, 360, 32), FONT_SMALL, ETextAlignment::TOPLEFT, Colors::WHITE, "");

		row.ban = std::make_shared<CButton>(Point(226, y - 4), AnimationPath::builtin("settingsWindow/button80"), CButton::tooltip(texts.translate("vcmi.lobby.mapBans.ban"), ""), [this, category](){ openBanList(category, true); });
		row.ban->setTextOverlay(texts.translate("vcmi.lobby.mapBans.ban"), FONT_SMALL, Colors::WHITE);
		row.unban = std::make_shared<CButton>(Point(312, y - 4), AnimationPath::builtin("settingsWindow/button80"), CButton::tooltip(texts.translate("vcmi.lobby.mapBans.unban"), ""), [this, category](){ openBanList(category, false); });
		row.unban->setTextOverlay(texts.translate("vcmi.lobby.mapBans.unban"), FONT_SMALL, Colors::WHITE);

		banRows.push_back(row);
	}
}

void ExtraOptionsTab::recreate(bool campaign)
{
	OptionsTabBase::recreate(campaign);
	updateBanRows();
}

void ExtraOptionsTab::updateBanRows()
{
	if(!SEL || !SEL->getStartInfo())
		return;

	const auto & bans = SEL->getStartInfo()->mapBans;
	const auto & texts = *LIBRARY->generaltexth;
	const bool editable = canChangeBans();

	for(size_t category = 0; category < banRows.size(); ++category)
	{
		auto & row = banRows[category];
		auto banned = namedEntities(category, bannedEntities(bans, category));

		std::string title = texts.translate("vcmi.lobby.mapBans." + banCategoryNames[category]);
		row.title->setText(banned.empty() ? title : title + " (" + std::to_string(banned.size()) + ")");

		std::string names;
		for(const auto & entry : banned)
			names += (names.empty() ? "" : ", ") + entry.second;
		row.names->setText(names.empty() ? texts.translate("vcmi.lobby.mapBans.none") : names);

		row.ban->block(!editable);
		row.unban->block(!editable || banned.empty());
	}
}

void ExtraOptionsTab::openBanList(size_t category, bool ban)
{
	if(!canChangeBans())
		return;

	const auto & bans = SEL->getStartInfo()->mapBans;
	auto banned = bannedEntities(bans, category);

	std::vector<int32_t> candidates;
	if(ban)
	{
		for(auto id : bannableEntities(category))
			if(!vstd::contains(banned, id))
				candidates.push_back(id);
	}
	else
		candidates = banned;

	auto entries = namedEntities(category, candidates);
	if(entries.empty())
		return;

	std::vector<std::string> names;
	std::vector<int32_t> ids;
	for(const auto & entry : entries)
	{
		ids.push_back(entry.first);
		names.push_back(entry.second);
	}

	auto imageLoader = [category, ids](size_t index) -> std::shared_ptr<IImage>
	{
		return index < ids.size() ? entityImage(category, ids[index]) : nullptr;
	};

	std::string title = LIBRARY->generaltexth->translate(ban ? "vcmi.lobby.mapBans.banTitle" : "vcmi.lobby.mapBans.unbanTitle");
	auto window = std::make_shared<CObjectListWindow>(names, nullptr, title, title, [category, ids, ban](int index)
	{
		// the lobby state may have changed since the list opened, the current bans are the base
		MapBansInfo bans = SEL->getStartInfo()->mapBans;
		setBanned(bans, category, ids.at(index), ban);
		sendBans(bans);
	}, 0, imageLoader, true, true);
	ENGINE->windows().pushWindow(window);
}
