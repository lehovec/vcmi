/*
 * QuickConnect.h, part of VCMI engine
 *
 * Authors: listed in file AUTHORS in main folder
 *
 * License: GNU General Public License v2.0 or later
 * Full text of license available in license.txt file, in main folder
 *
 */
#pragma once

#include "../../lib/network/NetworkInterface.h"

class GameConnection;

/// Offers to rejoin the online or LAN game that the player played last, when the client starts and the game still runs.
/// The client asks the server of the game in the background, a server that can not be reached or has no seat for the player is not reported.
class QuickConnect final : public INetworkClientListener, public std::enable_shared_from_this<QuickConnect>
{
	std::string hostname;
	uint16_t port;
	std::vector<std::string> names;

	std::shared_ptr<INetworkConnection> networkConnection;
	std::shared_ptr<GameConnection> gameConnection;

	void onConnectionFailed(const std::string & errorMessage) override;
	void onConnectionEstablished(const std::shared_ptr<INetworkConnection> & connection) override;
	void onPacketReceived(const std::shared_ptr<INetworkConnection> & connection, const std::vector<std::byte> & message) override;
	void onDisconnected(const std::shared_ptr<INetworkConnection> & connection, const std::string & errorMessage) override;

	/// Asks the player whether to rejoin the game as these players, on the main thread
	void offer(const std::vector<std::string> & players) const;

public:
	QuickConnect(std::string hostname, uint16_t port, std::vector<std::string> names);

	/// Remembers the game that the client plays on a server of another process
	static void remember(const std::string & hostname, uint16_t port, const std::vector<std::string> & names);
	static void forget();
	/// Asks the server of the remembered game, once in a run of the client
	static void start();
};
