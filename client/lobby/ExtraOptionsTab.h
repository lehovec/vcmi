/*
 * ExtraOptionsTab.h, part of VCMI engine
 *
 * Authors: listed in file AUTHORS in main folder
 *
 * License: GNU General Public License v2.0 or later
 * Full text of license available in license.txt file, in main folder
 *
 */
#pragma once

#include "OptionsTabBase.h"

class CButton;
class CLabel;
class CMultiLineLabel;

class ExtraOptionsTab : public OptionsTabBase
{
	/// One category of entities that the host can ban on the map
	struct BanRow
	{
		std::shared_ptr<CLabel> title;
		std::shared_ptr<CMultiLineLabel> names;
		std::shared_ptr<CButton> ban;
		std::shared_ptr<CButton> unban;
	};

	std::shared_ptr<CLabel> labelBansTitle;
	std::shared_ptr<CMultiLineLabel> labelBansHelp;
	std::vector<BanRow> banRows;

	void createBanRows();
	void updateBanRows();
	void openBanList(size_t category, bool ban);

public:
	ExtraOptionsTab();

	void recreate(bool campaign = false);
};
