# Browser play

Players who can't install VCMI can play a multiplayer game from a desktop or mobile browser. Each browser player gets a container that runs the VCMI client inside [Neko](https://github.com/m1k1o/neko). Neko streams the screen and sound to the browser over WebRTC, and sends mouse, keyboard and touch input back. Each client connects to the dedicated `vcmiserver` on the host, like an installed client does. Installed clients and browser clients play in the same game.

```
installed client ───────────────── TCP 3030 ───────────────────► vcmiserver (host)
browser ── HTTPS ──► Caddy ──► client-<player> (Neko + VCMI) ── TCP 3030 ──┘
browser ── WebRTC (UDP or TCP media port) ──► client-<player>
```

## Build the package

On a machine with this repository and the game files:

```sh
docker/browser-play/pack.sh
```

The result is `docker/browser-play/dist/vcmi-browser-play-<commit>.tar`, about 2.5 GB. It contains:
- the Docker image, with the VCMI client and the game files
- `install.sh` and the files it needs

Details:
- The game files are taken from `~/.local/share/vcmi`: `Data`, `Maps`, `Mp3` and `Mods`, without `Saves`. The active mods come from `~/.config/vcmi/modSettings.json`. Other paths: `pack.sh <data directory> <modSettings.json>`.
- The package contains the Heroes 3 game files, so keep it private.
- `build-image.sh` only builds and saves the image, to `dist/`. `pack.sh` runs it first.
- The first build compiles VCMI in Docker and takes about 10 minutes. Later builds reuse the result while the VCMI code doesn't change.

## Install on the host

Requirements:
- A Linux machine with a public IP address, Docker with the Compose plugin, and `python3`.
- A domain with a wildcard DNS record, e.g. `*.play.example.com`, that points to the machine.
- `vcmiserver` running on the machine. It must be built from **the commit in the package name**, and use the same mods as the package.

Copy the package to the machine, then run:

```sh
tar -xf vcmi-browser-play-<commit>.tar
vcmi-browser-play-<commit>/install.sh
```

On the first run, the script asks for:
- the domain
- the public IP address, detected automatically
- an optional e-mail for Let's Encrypt
- the port of `vcmiserver`
- the browser players, each with a name as used in the game and a password for the web login

Players who use an installed client aren't listed.

The script then:
1. Loads the image.
2. Saves the answers to `~/.config/vcmi-browser-play/players.json`. Set `VCMI_BROWSER_PLAY_DIR` for another directory.
3. Generates `compose.yaml` and `Caddyfile` in that directory, and starts the containers.
4. Offers to allow the containers through `ufw` to `vcmiserver`.
5. Checks that the containers reach `vcmiserver` and that the DNS records point to the machine.
6. Prints the play links and the ports to open in the firewall of the hosting provider:
   - TCP 80 and 443 for the web pages
   - TCP and UDP from port 52000, one port per browser player, for the video
   - TCP of the `vcmiserver` port, for installed clients

To change the players, edit `players.json` and run `install.sh` again. Containers whose settings didn't change keep running.

`players.json` has these fields:

| Field | Meaning |
|---|---|
| `domain` | Players open `https://<player>.<domain>` |
| `publicIp` | Public IP address of the machine, used for the WebRTC media. Optional with `tunnel`: each client then detects it when it starts |
| `tunnel` | Optional ID of a Cloudflare Tunnel that serves the web pages instead of Caddy |
| `stunServer` | Optional STUN server, as `host:port`, for a machine behind a home router |
| `acmeEmail` | Optional e-mail for the Let's Encrypt account |
| `image` | Set by `install.sh` to the image of the package |
| `serverPort` | Port of `vcmiserver` |
| `firstMediaPort` | Media port of the first player. The next players use the next ports |
| `players` | Each browser player: `name` as used in the game, `password` for the web login. An optional `slug` sets the subdomain |

### Behind a home router: Cloudflare Tunnel

Use this when the machine has no public IP address of its own. The web pages go through a [Cloudflare Tunnel](https://developers.cloudflare.com/cloudflare-one/connections/connect-networks/) instead of Caddy, so ports 80 and 443 stay closed and no wildcard DNS record is needed. The domain must use Cloudflare DNS.

```
browser ── HTTPS ──► Cloudflare ──► cloudflared ──► client-<player> (Neko + VCMI)
browser ── WebRTC (UDP or TCP media port, directly to the home address) ──► client-<player>
```

1. Create the tunnel and one DNS record per browser player:

   ```sh
   cloudflared tunnel login
   cloudflared tunnel create vcmi-browser-play
   cloudflared tunnel route dns vcmi-browser-play <player>.<domain>
   ```

2. Copy the credentials of the tunnel to the configuration directory:

   ```sh
   mkdir -p ~/.config/vcmi-browser-play
   cp ~/.cloudflared/<tunnel id>.json ~/.config/vcmi-browser-play/tunnel-credentials.json
   ```

3. Write `~/.config/vcmi-browser-play/players.json` with `tunnel` and without `publicIp`, then run `install.sh`:

   ```json
   {
   	"domain": "example.com",
   	"tunnel": "<tunnel id>",
   	"stunServer": "stun.cloudflare.com:3478",
   	"image": "",
   	"serverPort": 3030,
   	"firstMediaPort": 52000,
   	"players": [
   		{ "name": "Alice", "password": "change-me", "slug": "play" }
   	]
   }
   ```

   Alice then plays at `https://play.example.com`.

4. Forward the media ports in the router to the machine: TCP and UDP from port 52000, one port per browser player.

The tunnel carries only the web pages. The video goes directly to the home address:
- With the forwarded port it works from every network.
- Without it, `stunServer` lets the browser and the client find a direct path through both routers. That fails on networks that give every connection another port, which is common for mobile data.
- The player sees the home IP address in the connection details of the browser.

### Update

After `vcmiserver` is updated to a new commit:
1. Build a new package from that commit.
2. Extract it on the host and run its `install.sh`. It reuses `players.json` and replaces the containers.
3. Browser players rejoin the game through the menu.

### Turn notifications

Start the server with `vcmiserver --on-turn-start ~/.config/vcmi-browser-play/notify-turn.sh`. The script posts to [ntfy](https://ntfy.sh); set `NTFY_URL` for another ntfy server.
- Browser players get every turn notification, with their play link.
- Installed-client players get one only when they're offline.

## Playing in the browser

1. Open your link and log in with any display name and your password.
2. Tap or click the screen to take control.
3. The first time, and after the container restarts, join the game from the menu:
   1. **New Game → Multiplayer → Join → OK**. Your name is already filled in.
   2. The list shows the server only while the game is still in the lobby. For a running game, use the button at the top right of the list instead. It opens the server address, already filled in; confirm it.
   3. Confirm **Join the game room**.

Closing the tab doesn't leave the game: the client keeps running, and the next visit continues where you left off. To the server and the other players, you stay online.

### On a phone or tablet

- Hold the phone in landscape. VCMI doesn't support portrait.
- Use the fullscreen button. On an iPhone, Safari can't go fullscreen; add the page to the home screen instead.
- Pick a screen size in the resolution menu that matches your device. The interface then has the same size as VCMI on a phone:

  | Device | Screen size |
  |---|---|
  | Most current phones (20:9) | `1336x600` |
  | iPhone (19.5:9) | `1296x600` |
  | 18:9 phones | `1200x600` |
  | 16:9 phones | `1064x600` |
  | Tablets (4:3) | `1024x768` or `800x600` |
  | Desktop | `1280x720` or larger |

  The menu also lists sizes below 800x600 and portrait sizes. VCMI doesn't support them.

- Touch works as in VCMI on Android:
  - tap to click
  - press and hold for the information popup (right click)
  - drag to scroll the map
  - pinch to zoom
- The keyboard button under the video opens the on-screen keyboard, for chat and save names.
- Sound starts after the first tap.

## Resources

Measured on a desktop CPU, per browser player:

| State | CPU | Memory |
|---|---|---|
| Nobody watching, main menu | about 0.5 core | about 250 MB |
| Watching, in a game | about 0.8 core | 200–550 MB |
| Watching, host of the game (runs the AI players) | about 1.3 cores | 200–550 MB |

The client redraws its screen 30 times a second even when nobody watches. Each viewer also needs one H.264 encoder.

## Troubleshooting

The commands below run in `~/.config/vcmi-browser-play`. `<player>` is the subdomain of the player.

- Client log: `docker compose exec client-<player> cat /var/log/neko/vcmi.log`
- Neko log: `docker compose logs client-<player>`
- Restart a client: `docker compose restart client-<player>`. The player then rejoins through the menu.
- Stop everything: `docker compose down`. The players' settings are kept in Docker volumes.
- No video, but the page loads: the media port is blocked, or `publicIp` is wrong. Neko tries UDP first, then TCP on the same port.
  Behind a home router, forward the media port to the machine. A browser in the same home network as the machine gets no video, unless the router supports NAT loopback; test from mobile data.
