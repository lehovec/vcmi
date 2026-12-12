/*
 * QuickConnect.cpp, part of VCMI engine
 *
 * Authors: listed in file AUTHORS in main folder
 *
 * License: GNU General Public License v2.0 or later
 * Full text of license available in license.txt file, in main folder
 *
 */
#include "StdInc.h"
#include "QuickConnect.h"

#include "CMainMenu.h"
#include "../CServerHandler.h"
#include "../GameEngine.h"
#include "../GameInstance.h"
#include "../gui/WindowHandler.h"
#include "../windows/InfoWindows.h"

#include "../../lib/CConfigHandler.h"
#include "../../lib/networkPacks/PacksForLobby.h"
#include "../../lib/serializer/GameConnection.h"
#include "../../lib/texts/MetaString.h"

namespace
{
/// The query that runs, kept until the client stops: the network thread may still report on its connection
std::shared_ptr<QuickConnect> query;
}

QuickConnect::QuickConnect(std::string hostname, uint16_t port, std::vector<std::string> names)
	: hostname(std::move(hostname))
	, port(port)
	, names(std::move(names))
{
}

void QuickConnect::remember(const std::string & hostname, uint16_t port, const std::vector<std::string> & names)
{
	Settings game = settings.write["server"]["quickConnect"];
	game["hostname"].String() = hostname;
	game["port"].Integer() = port;
	game["names"].Vector().clear();
	for(const auto & name : names)
		game["names"].Vector().emplace_back(name);
}

void QuickConnect::forget()
{
	Settings game = settings.write["server"]["quickConnect"];
	game["hostname"].String().clear();
	game["port"].Integer() = 0;
	game["names"].Vector().clear();
}

void QuickConnect::start()
{
	if(query || settings["session"]["headless"].Bool())
		return;

	const auto & game = settings["server"]["quickConnect"];
	if(game["hostname"].String().empty() || game["names"].Vector().empty())
		return;

	std::vector<std::string> names;
	for(const auto & name : game["names"].Vector())
		names.push_back(name.String());

	query = std::make_shared<QuickConnect>(game["hostname"].String(), static_cast<uint16_t>(game["port"].Integer()), names);
	logNetwork->info("Asking %s:%d whether the game of %s still runs", query->hostname, query->port, names.front());
	GAME->server().getNetworkHandler().connectToRemote(*query, query->hostname, query->port);
}

void QuickConnect::onConnectionFailed(const std::string & errorMessage)
{
	// e.g. the server is down for a while, the game may still continue later
	logNetwork->info("Quick connect: %s:%d can not be reached: %s", hostname, port, errorMessage);
}

void QuickConnect::onConnectionEstablished(const std::shared_ptr<INetworkConnection> & connection)
{
	networkConnection = connection;
	gameConnection = std::make_shared<GameConnection>(connection);
	gameConnection->enterLobbyConnectionMode();

	LobbyQueryRejoin queryRejoin;
	queryRejoin.uuid = settings["server"]["deviceId"].String() + LobbyClientConnected::DEVICE_ID_SEPARATOR;
	queryRejoin.names = names;
	gameConnection->sendPack(queryRejoin);
}

void QuickConnect::onPacketReceived(const std::shared_ptr<INetworkConnection> & connection, const std::vector<std::byte> & message)
{
	std::vector<std::string> players;
	try
	{
		auto pack = gameConnection->retrievePack(message);
		auto * rejoinOffer = dynamic_cast<LobbyRejoinOffer *>(pack.get());
		if(!rejoinOffer)
			return;
		players = rejoinOffer->players;
	}
	catch(const std::exception & e)
	{
		logNetwork->warn("Quick connect: failed to read the answer of %s:%d: %s", hostname, port, e.what());
	}

	connection->close();
	offer(players);
}

void QuickConnect::onDisconnected(const std::shared_ptr<INetworkConnection> & connection, const std::string & errorMessage)
{
	// a server without the query closes the connection without an answer
}

void QuickConnect::offer(const std::vector<std::string> & players) const
{
	ENGINE->dispatchMainThread([self = shared_from_this(), players]()
	{
		// The game is kept: an empty answer also comes when the seats are held by another device of the player
		// (e.g. playing on PC while the phone app starts), or when the answer could not be read.
		// A game that ended is replaced by the next online game the player joins, or forgotten when the player declines.
		if(players.empty())
		{
			logNetwork->info("Quick connect: no game to rejoin on %s:%d now", self->hostname, self->port);
			return;
		}

		// the player may have started another game while the server was answering
		if(GAME->server().getState() != EClientState::NONE || !ENGINE->windows().topWindow<CMenuScreen>())
		{
			logNetwork->info("Quick connect: the player is no longer in the main menu, the game on %s:%d is not offered", self->hostname, self->port);
			return;
		}

		logNetwork->info("Quick connect: offering to rejoin the game on %s:%d as %s", self->hostname, self->port, boost::algorithm::join(players, ", "));

		MetaString text;
		text.appendTextID("vcmi.mainMenu.quickConnect");
		text.replaceRawString(self->hostname);
		text.replaceRawString(boost::algorithm::join(players, ", "));

		CInfoWindow::showYesNoDialog(text.toString(&GAME->translator()), {},
			[self]()
			{
				CMainMenu::rejoinGame(self->hostname, self->port, self->names);
			},
			[]()
			{
				forget();
			});
	});
}
