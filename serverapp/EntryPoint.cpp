/*
 * EntryPoint.cpp, part of VCMI engine
 *
 * Authors: listed in file AUTHORS in main folder
 *
 * License: GNU General Public License v2.0 or later
 * Full text of license available in license.txt file, in main folder
 *
 */
#include "StdInc.h"

#include <vstd/DateUtils.h>

#include "../server/CVCMIServer.h"
#include "../server/ServerLibraryReloader.h"
#include "../server/CreatureValueEstimator.h"

#include "../lib/CConsoleHandler.h"
#include "../lib/logging/CBasicLogConfigurator.h"
#include "../lib/VCMIDirs.h"
#include "../lib/GameLibrary.h"
#include "../lib/CConfigHandler.h"
#include "../lib/filesystem/Filesystem.h"
#include "../lib/modding/CModHandler.h"
#include "../lib/modding/LibraryLoadContext.h"
#include "../lib/modding/ModUtility.h"
#include "../lib/modding/ModManager.h"
#include "callback/EditorCallback.h"
#include "campaign/CampaignHandler.h"
#include "mapping/CMap.h"
#include "mapping/CMapService.h"
#include "modding/ModDescription.h"
#include "texts/CGeneralTextHandler.h"
#include "texts/Languages.h"
#include "texts/TextOperations.h"
#include "../luascript/LuaModule.h"

#include <boost/program_options.hpp>
#include <boost/uuid/random_generator.hpp>
#include <boost/uuid/uuid_io.hpp>

#if BOOST_VERSION >= 108600
// TODO: upgrade code to use v2 API instead of deprecated v1
#include <boost/process/v1/child.hpp>
#include <boost/process/v1/search_path.hpp>
namespace bprocess = boost::process::v1;
#else
#include <boost/process/child.hpp>
#include <boost/process/search_path.hpp>
namespace bprocess = boost::process;
#endif

#include <vcmi/scripting/Service.h>

static const std::string SERVER_NAME_AFFIX = "server";
static const std::string SERVER_NAME = std::string(GameConstants::VCMI_PROJECT_NAME_VERSIONED) + " (" + SERVER_NAME_AFFIX + ')';

/// Runs the command of --on-turn-start with the player name, color, day, "online" or "offline" and the notification topic
class TurnStartCommand
{
	boost::filesystem::path command;
	std::vector<std::unique_ptr<bprocess::child>> running;

	static std::string eventName(HumanTurnStart::Event event)
	{
		switch(event)
		{
			case HumanTurnStart::Event::TURN:
				return "turn";
			case HumanTurnStart::Event::BATTLE:
				return "battle";
			case HumanTurnStart::Event::BATTLE_MOVE:
				return "battle-move";
			case HumanTurnStart::Event::REMINDER:
				return "reminder";
		}
		throw std::runtime_error("Unknown notification event");
	}

public:
	explicit TurnStartCommand(boost::filesystem::path command)
		: command(std::move(command))
	{
	}

	TurnStartCommand(const TurnStartCommand &) = delete;
	TurnStartCommand & operator=(const TurnStartCommand &) = delete;

	~TurnStartCommand()
	{
		// a child still running when destroyed is terminated, e.g. a notification sent right before the game ends.
		// Detaching is not enough: the service manager stops whatever is left of the server once it exits
		const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(5);
		for(auto & child : running)
		{
			std::error_code ec;
			// polled, wait_until of boost.process v1 is deprecated as unreliable
			while(child->running(ec) && std::chrono::steady_clock::now() < deadline)
				std::this_thread::sleep_for(std::chrono::milliseconds(50));

			if(child->running(ec))
			{
				logGlobal->warn("Notification command is still running when the server stops, it is left running");
				child->detach();
			}
		}
	}

	void run(const HumanTurnStart & turnStart)
	{
		std::erase_if(running, [](const auto & child)
		{
			std::error_code ec;
			return !child->running(ec);
		});

		// arguments are passed without a shell, a player name can not inject a command
		std::vector<std::string> args = {turnStart.name, turnStart.player.toString(), std::to_string(turnStart.day), turnStart.online ? "online" : "offline", turnStart.topic, eventName(turnStart.event), turnStart.opponent};

		std::error_code ec;
		auto child = std::make_unique<bprocess::child>(command, args, ec);
		if(ec)
		{
			logGlobal->error("Failed to run %s for the turn of %s: %s", command.string(), turnStart.name, ec.message());
			return;
		}

		logGlobal->info("Running %s for the %s of %s", command.string(), eventName(turnStart.event), turnStart.name);
		running.push_back(std::move(child));
	}
};

/// Writes the status of the game as JSON for tools outside of the game, replacing the file at once so that a reader never sees half of it
static void writeServerStatus(const boost::filesystem::path & path, const ServerStatus & status)
{
	static const std::map<ServerStatus::Wait, std::string> waitNames = {
		{ServerStatus::Wait::NONE, ""},
		{ServerStatus::Wait::TURN, "turn"},
		{ServerStatus::Wait::BATTLE, "battle"},
	};

	JsonNode root;
	root["day"].Integer() = status.day;
	root["updated"].Integer() = std::chrono::duration_cast<std::chrono::seconds>(std::chrono::system_clock::now().time_since_epoch()).count();
	root["players"].Vector();
	root["battles"].Vector();
	for(const auto & player : status.players)
	{
		JsonNode entry;
		entry["name"].String() = player.name;
		entry["color"].String() = player.color.toString();
		entry["human"].Bool() = player.human;
		entry["online"].Bool() = player.online;
		entry["makingTurn"].Bool() = player.makingTurn;
		entry["wait"].String() = waitNames.at(player.wait);
		entry["waitingSince"].Integer() = player.waitingSince;
		root["players"].Vector().push_back(entry);
	}
	for(const auto & battle : status.battles)
	{
		JsonNode entry;
		entry["attacker"].String() = battle.attacker.toString();
		entry["defender"].String() = battle.defender.isValidPlayer() ? battle.defender.toString() : "neutral";
		root["battles"].Vector().push_back(entry);
	}

	const auto temporary = path.string() + ".tmp";
	boost::system::error_code directoryError;
	boost::filesystem::create_directories(path.parent_path(), directoryError);
	{
		std::ofstream file(temporary, std::ios::binary | std::ios::trunc);
		file << root.toString();
		if(!file)
		{
			logGlobal->error("Failed to write the server status to %s", temporary);
			return;
		}
	}
	boost::system::error_code ec;
	boost::filesystem::rename(temporary, path, ec);
	if(ec)
		logGlobal->error("Failed to replace the server status %s: %s", path.string(), ec.message());
}

/// A command without a directory is searched in PATH, a relative path is relative to the directory the server was started in
static boost::filesystem::path findTurnStartCommand(const std::string & command, const boost::filesystem::path & launchDirectory)
{
	const boost::filesystem::path commandPath(command);
	if(commandPath.has_parent_path())
		return boost::filesystem::absolute(commandPath, launchDirectory);
	return bprocess::search_path(command);
}

/// Secret of this server installation, created on first use. Notification topics derived from it stay the same after a restart
static std::string loadNotificationSecret()
{
	const auto path = VCMIDirs::get().userConfigPath() / "notification-secret.txt";

	if(boost::filesystem::exists(path))
	{
		std::ifstream file(path.c_str());
		std::string secret;
		std::getline(file, secret);
		if(secret.empty())
			throw std::runtime_error("Notification secret in " + path.string() + " is empty");
		return secret;
	}

	const auto secret = boost::uuids::to_string(boost::uuids::random_generator()());
	std::ofstream file(path.c_str());
	file << secret << '\n';
	if(!file)
		throw std::runtime_error("Failed to write notification secret to " + path.string());
	logGlobal->info("Created notification secret in %s", path.string());
	return secret;
}

static void exportLuaApiDocs(const boost::filesystem::path & outPath)
{
	auto scriptHandler = std::make_unique<scripting::LuaModule>();
	scriptHandler->exportDocs(outPath);

	logGlobal->info("Lua API documentation export complete");
	logGlobal->info("Generated files can be found in " + TextOperations::filesystemPathToUtf8(outPath) + " directory");
}

/// Loads library with active mods of provided mod manager
static std::unique_ptr<GameLibrary> loadLibrary(ModManager & mods)
{
	auto library = std::make_unique<GameLibrary>();
	library->initializeFilesystem(mods.createSnapshot());
	library->initializeLibrary();
	mods.setValidatedChecksums(library->modh->getValidatedChecksums());
	return library;
}

/// Creates preset with modID and all its submods except disabledMods, and returns mod manager that uses it
static std::unique_ptr<ModManager> activateExportPreset(const std::string & presetName, const std::string & modID, const std::set<std::string> & disabledMods)
{
	auto mods = std::make_unique<ModManager>();
	mods->createNewPreset(presetName);
	mods->activatePreset(presetName);
	mods = std::make_unique<ModManager>();
	mods->tryEnableMods({modID});

	for (const auto & submod : mods->getModSettings(modID))
	{
		try
		{
			std::string fullModID = modID + '.' + submod.first;
			if (!submod.second && !disabledMods.count(fullModID))
				mods->tryEnableMods({fullModID});
		}
		catch (const std::exception &)
		{
			// failed to enable mod - ignore, will be logged later
		}
	}

	// mods that depend on disabled ones are expected to fail
	if (disabledMods.empty())
	{
		for (const auto & submod : mods->getModSettings(modID))
			if (!submod.second)
				logGlobal->warn("Failed to enable submod %s", submod.first);
	}

	// Disable only after enabling everything else - other submods (e.g. compatibility patches) may pull these back in as dependencies
	for (const auto & disabledModID : disabledMods)
	{
		try
		{
			if (mods->isModActive(disabledModID))
				mods->tryDisableMod(disabledModID);
		}
		catch (const std::exception & e)
		{
			logGlobal->warn("Failed to disable mod %s for translation export: %s", disabledModID, e.what());
		}
	}

	return mods;
}

/// Returns all mods that are loaded before modID due to its direct or indirect (soft) dependencies
static std::set<TModID> collectDependencies(const ModManager & mods, const TModID & modID)
{
	const auto allMods = mods.getAllMods();
	std::set<TModID> result;
	std::vector<TModID> queue = {modID};

	while (!queue.empty())
	{
		const auto & description = mods.getModDescription(queue.back());
		queue.pop_back();

		for (const auto * dependencies : {&description.getDependencies(), &description.getSoftDependencies()})
			for (const auto & dependency : *dependencies)
				if (vstd::contains(allMods, dependency) && result.insert(dependency).second)
					queue.push_back(dependency);
	}
	return result;
}

/// Exports texts of maps and campaigns from modID and its submods
static void exportMapTexts(const std::string & modID, std::map<std::string, ExportedStrings> & textsByMod)
{
	CMapService mapService;

	logGlobal->info("Searching for available maps");
	std::unordered_set<ResourcePath> mapList = CResourceHandler::get()->getFilteredFiles([&](const ResourcePath & ident)
	{
		return ident.getType() == EResType::MAP;
	});

	std::vector<std::unique_ptr<CMap>> loadedMaps;
	std::vector<std::shared_ptr<Campaign>> loadedCampaigns;

	logGlobal->info("Loading maps for export");
	for (auto const & mapName : mapList)
	{
		try
		{
			std::string mapModName = LIBRARY->modh->findResourceOrigin(mapName);
			if (mapModName != modID && !mapModName.starts_with(modID + '.'))
				continue;

			EditorCallback cb(nullptr);
			// load and drop loaded map - we only need loader to run over all maps
			loadedMaps.push_back(mapService.loadMap(mapName, &cb));
		}
		catch(std::exception & e)
		{
			logGlobal->warn("Map %s is invalid. Message: %s", mapName.getName(), e.what());
		}
	}

	logGlobal->info("Searching for available campaigns");
	std::unordered_set<ResourcePath> campaignList = CResourceHandler::get()->getFilteredFiles([&](const ResourcePath & ident)
	{
		return ident.getType() == EResType::CAMPAIGN;
	});

	logGlobal->info("Loading campaigns for export");
	for (auto const & campaignName : campaignList)
	{
		try
		{
			std::string campaignModName = LIBRARY->modh->findResourceOrigin(campaignName);
			if (campaignModName != modID && !campaignModName.starts_with(modID + '.'))
				continue;

			loadedCampaigns.push_back(CampaignHandler::getCampaign(campaignName.getName()));
			for (auto const & part : loadedCampaigns.back()->allScenarios())
			{
				EditorCallback cb(nullptr);
				loadedMaps.push_back(loadedCampaigns.back()->getMap(part, &cb));
			}
		}
		catch(std::exception & e)
		{
			logGlobal->warn("Campaign %s is invalid. Message: %s", campaignName.getName(), e.what());
		}
	}

	// map and campaign texts are owned by maps and campaigns themselves, not by the library
	for (auto const & map : loadedMaps)
		map->texts->exportAllTexts(textsByMod, false);

	for (auto const & campaign : loadedCampaigns)
		campaign->getTexts()->exportAllTexts(textsByMod, false);
}

static void generateTranslations(const std::string & modID)
{
	initializeBaseFilesystem(false);

	// compatibility patches must be disabled like regular mods, or they would hide strings of mods they depend on
	{
		Settings autoEnable = settings.write["session"]["disableCompatibilityAutoEnable"];
		autoEnable->Bool() = true;
	}

	ModManager modsInfo;
	std::string oldPresetName = modsInfo.getActivePreset();
	std::vector<std::string> exportPresets;

	std::map<std::string, ExportedStrings> textsByMod;

	// submods that modify strings of modID, detected so far
	std::set<std::string> overridingMods;

	// Loads library without disabledMods and exports strings of non-overriding mods. Any newly found overriding submods are added to overridingMods
	const auto exportPass = [&](const std::set<std::string> & disabledMods)
	{
		exportPresets.push_back("translation-export-" + std::to_string(exportPresets.size()));
		auto mods = activateExportPreset(exportPresets.back(), modID, disabledMods);
		setGameLibrary(loadLibrary(*mods));

		std::map<std::string, ExportedStrings> passTexts;
		LIBRARY->generaltexth->exportAllTexts(passTexts, false);

		for (const auto & [exportedModID, exported] : passTexts)
		{
			if (exportedModID.find('.') == std::string::npos)
				continue;

			for (const auto & otherModID : exported.overridenMods)
				if (otherModID == modID || otherModID.starts_with(modID + '.'))
					overridingMods.insert(exportedModID);
		}

		// new strings of overriding mods are exported into their parent mod, so they are only visible while overriding mod is enabled
		for (auto & [exportedModID, exported] : passTexts)
			if (!overridingMods.count(exportedModID))
				textsByMod[exportedModID].strings.merge(exported.strings);

		return passTexts;
	};

	std::set<std::string> exportedOverrides;
	for (bool firstPass = true;; firstPass = false)
	{
		size_t knownOverrides = overridingMods.size();
		exportPass(overridingMods);

		// map and campaign texts are not affected by overriding mods
		if (firstPass)
		{
			std::map<std::string, ExportedStrings> mapTexts;
			exportMapTexts(modID, mapTexts);
			for (auto & [exportedModID, exported] : mapTexts)
				textsByMod[exportedModID].strings.merge(exported.strings);
		}

		// Mod may be detected as overriding only once all mods that hide its strings are disabled
		if (overridingMods.size() == knownOverrides)
			break;

		// Several mods may override same string (e.g. compatibility patch on top of rebalance mod), and only the last loaded one is visible
		// So export each overriding mod with only its own dependencies enabled
		for (;;)
		{
			auto nextMod = std::ranges::find_if(overridingMods, [&](const std::string & mod){ return !exportedOverrides.count(mod); });
			if (nextMod == overridingMods.end())
				break;

			std::string overridingMod = *nextMod;
			exportedOverrides.insert(overridingMod);
			logGlobal->info("Exporting strings overriden by %s", overridingMod);

			std::set<std::string> disabledMods = overridingMods;
			disabledMods.erase(overridingMod);
			for (const auto & dependency : collectDependencies(modsInfo, overridingMod))
				disabledMods.erase(dependency);

			auto passTexts = exportPass(disabledMods);
			textsByMod[overridingMod].strings = std::move(passTexts[overridingMod].strings);
		}
	}

	const boost::filesystem::path outPath = VCMIDirs::get().userExtractedPath() / "translationFull";
	boost::filesystem::create_directories(outPath);

	for(const auto & modEntry : textsByMod)
	{
		JsonNode output;

		if (modEntry.first != modID && !modEntry.first.starts_with(modID + '.'))
			continue;

		for(const auto & stringEntry : modEntry.second.strings)
			output[stringEntry.first].String() = stringEntry.second;

		if (!output.isNull())
		{
			std::string preferredLanguage = Languages::getPreferredLanguage();
			std::string filename = boost::replace_all_copy(modEntry.first, ".", "/Mods/");
			const boost::filesystem::path dirPath = outPath / filename / "Content/translation/";
			boost::filesystem::create_directories(dirPath);
			const boost::filesystem::path filePath = dirPath / (preferredLanguage + ".json");
			std::ofstream file(filePath.c_str());
			file << output.toString();
		}
	}

	ModManager mods;
	mods.activatePreset(oldPresetName);
	for (const auto & presetName : exportPresets)
		mods.deletePreset(presetName);
	logGlobal->info("Translation export complete");
	logGlobal->info("Extracted files can be found in " + TextOperations::filesystemPathToUtf8(outPath) + " directory\n");

}

static void exportConfiguration(const LibraryLoadContext & context)
{
	const boost::filesystem::path outPath = VCMIDirs::get().userExtractedPath() / "configuration";

	boost::filesystem::create_directories(outPath);

	const std::vector<std::string> contentNames = { "heroClasses", "artifacts", "creatures", "factions", "objects", "heroes", "spells", "skills" };

	for(const auto & contentName : contentNames)
	{
		const auto & content = context.content[contentName];

		auto contentOutPath = outPath / contentName;
		boost::filesystem::create_directories(contentOutPath);

		for(const auto & iter : content.modData)
		{
			const JsonNode & modData = iter.second.modData;

			for(const auto & nameAndObject : modData.Struct())
			{
				const JsonNode & object = nameAndObject.second;

				std::string name = ModUtility::makeFullIdentifier(object.getModScope(), contentName, nameAndObject.first);

				boost::algorithm::replace_all(name, ":", "_");

				const boost::filesystem::path filePath = contentOutPath / (name + ".json");
				std::ofstream file(filePath.c_str());
				file << object.toString();
			}
		}
	}

	logGlobal->info("Configuration export complete");
	logGlobal->info("Extracted files can be found in " + TextOperations::filesystemPathToUtf8(outPath) + " directory");
}

static void handleCommandOptions(int argc, const char * argv[], boost::program_options::variables_map & options)
{
	boost::program_options::options_description opts("Allowed options");
	opts.add_options()
	("help,h", "display help and exit")
	("version,v", "display version information and exit")
	("run-by-client", "indicate that server launched by client on same machine")
	("dummy-run", "Shutdown immediately after loading was sucessful")
	("creature-values", "Compute AI values and fight values of all creatures and compare them against configured values")
	("export-config", "Export configuration of game objects from all active mods into json files")
	("translate-mod", boost::program_options::value<std::string>(), "Export translations for specified mod")
	("export-lua-docs", boost::program_options::value<std::string>(), "Export Lua scripting API documentation to specified directory")
	("port", boost::program_options::value<ui16>(), "port at which server will listen to connections from client")
	("lobby", "start server in lobby mode in which server connects to a global lobby")
	("resume", "resume the game of the newest autosave, players rejoin it under their names")
	("on-turn-start", boost::program_options::value<std::string>(), "command to run when the turn of a human player starts, another player attacks them, or the game still waits for them, with the player name, color, day, online or offline, the notification topic of the player, the event (turn, battle, battle-move or reminder) and the attacker of a battle or the hours of waiting as arguments")
	("remind-after", boost::program_options::value<double>(), "hours after which, and then again every as many hours, the command of --on-turn-start reminds a human player that the game waits for them")
	("status-file", boost::program_options::value<std::string>(), "file to which the server writes the status of the game as JSON when it changes: players, whose turn it is and since when, and battles");

	if(argc > 1)
	{
		try
		{
			boost::program_options::store(boost::program_options::parse_command_line(argc, argv, opts), options);
		}
		catch(boost::program_options::error & e)
		{
			std::cerr << "Failure during parsing command-line options:\n" << e.what() << std::endl;
		}
	}

	boost::program_options::notify(options);

	if(options.count("help"))
	{
		auto time = std::time(nullptr);
		std::tm tm = vstd::safeLocalTime(time);
		printf("%s - A Heroes of Might and Magic 3 clone\n", GameConstants::VCMI_PROJECT_NAME_VERSIONED);
		printf("Copyright (C) 2007-%d VCMI dev team - see AUTHORS file\n", tm.tm_year + 1900);
		printf("This is free software; see the source for copying conditions. There is NO\n");
		printf("warranty; not even for MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.\n");
		printf("\n");
		std::cout << opts;
		exit(0);
	}

	if(options.count("translate-mod"))
	{
		std::string modID = options["translate-mod"].as<std::string>();
		generateTranslations(modID);
		exit(0);
	}

	if(options.count("export-lua-docs"))
	{
		exportLuaApiDocs(options["export-lua-docs"].as<std::string>());
		exit(0);
	}

	if(options.count("version"))
	{
		printf("%s\n", GameConstants::VCMI_VERSION);
		std::cout << VCMIDirs::get().genHelpString();
		exit(0);
	}
}

int main(int argc, const char * argv[])
{
	const auto launchDirectory = boost::filesystem::current_path();

	// Correct working dir executable folder (not bundle folder) so we can use executable relative paths
	boost::filesystem::current_path(boost::filesystem::system_complete(argv[0]).parent_path());

	CConsoleHandler console;
	CBasicLogConfigurator logConfigurator(VCMIDirs::get().userLogsPath() / "VCMI_Server_log.txt", &console);
	logConfigurator.configureDefault();
	logGlobal->info(SERVER_NAME);

	boost::program_options::variables_map opts;
	handleCommandOptions(argc, argv, opts);
	int exitCode = 0;
	initializeBaseFilesystem(false);
	auto mods = std::make_unique<ModManager>();
	auto library = std::make_unique<GameLibrary>();
	library->initializeFilesystem(mods->createSnapshot());
	logConfigurator.configure();

	if(opts.count("export-config"))
	{
		LibraryLoadContext context(*library);
		library->initializeLibrary(context);
		exportConfiguration(context);
	}
	else
		library->initializeLibrary();
	mods->setValidatedChecksums(library->modh->getValidatedChecksums());
	setGameLibrary(std::move(library));

	if(opts.count("creature-values"))
	{
		CreatureValueEstimator::run();
	}
	else if(opts.count("on-turn-start") && !boost::filesystem::exists(findTurnStartCommand(opts["on-turn-start"].as<std::string>(), launchDirectory)))
	{
		logGlobal->error("Command %s for --on-turn-start does not exist", opts["on-turn-start"].as<std::string>());
		exitCode = 1;
	}
	else if(!opts.count("dummy-run") && !opts.count("export-config"))
	{
		bool connectToLobby = opts.count("lobby");
		bool runByClient = opts.count("run-by-client");
		uint16_t port = settings["server"]["localPort"].Integer();
		if(opts.count("port"))
			port = opts["port"].as<uint16_t>();

		CVCMIServer server(port, runByClient, std::make_unique<ServerLibraryReloader>(std::move(mods)));

		if(opts.count("on-turn-start"))
		{
			auto turnStartCommand = std::make_shared<TurnStartCommand>(findTurnStartCommand(opts["on-turn-start"].as<std::string>(), launchDirectory));
			server.humanTurnStartListener = [turnStartCommand](const HumanTurnStart & turnStart)
			{
				turnStartCommand->run(turnStart);
			};
			server.notificationSecret = loadNotificationSecret();
		}

		if(opts.count("remind-after"))
			server.turnReminderInterval = std::chrono::seconds(static_cast<int64_t>(opts["remind-after"].as<double>() * 3600));

		if(opts.count("status-file"))
		{
			const auto statusPath = boost::filesystem::absolute(opts["status-file"].as<std::string>(), launchDirectory);
			server.serverStatusListener = [statusPath](const ServerStatus & status)
			{
				writeServerStatus(statusPath, status);
			};
		}

		server.prepare(connectToLobby, true);

		bool resumeFailed = false;
		if(opts.count("resume"))
		{
			try
			{
				if(!server.resumeNewestAutosave())
					logGlobal->info("No autosave to resume, waiting for players in the lobby");
			}
			catch(const std::exception & e)
			{
				logGlobal->error("Failed to resume the game: %s", e.what());
				resumeFailed = true;
				exitCode = 1;
			}
		}

		if(!resumeFailed)
			server.run();
		// CVCMIServer destructor must be called here - before LIBRARY cleanup
	}

	logConfigurator.deconfigure();

	setGameLibrary(nullptr);
	return exitCode;
}
