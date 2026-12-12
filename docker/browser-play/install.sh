#!/usr/bin/env bash
# Installs or updates browser play from this package: loads the image, asks for the players on the first run and
# starts the browser clients. Run it again after editing the configuration or with a newer package. See README.md.
set -euo pipefail

here=$(cd "$(dirname "$0")" && pwd)
config_dir=${VCMI_BROWSER_PLAY_DIR:-$HOME/.config/vcmi-browser-play}
config="$config_dir/players.json"
compose_file="$config_dir/compose.yaml"

fail() { echo "Error: $*" >&2; exit 1; }
warn() { echo "Warning: $*" >&2; }
ask() { # prompt, default
	local answer
	read -rp "$1${2:+ [$2]}: " answer
	echo "${answer:-${2:-}}"
}
config_value() { # key, empty when it is not set
	python3 -c 'import json, sys; print(json.load(open(sys.argv[1])).get(sys.argv[2]) or "")' "$config" "$1"
}
reaches_server() {
	docker compose -f "$compose_file" exec -T "$first_service" timeout 3 bash -c "< /dev/tcp/host.docker.internal/$server_port" 2> /dev/null
}

# shellcheck source=/dev/null
. "$here/image.env"

command -v docker > /dev/null || fail "Docker is not installed. Install Docker Engine with the Compose plugin:
https://docs.docker.com/engine/install/"
docker compose version > /dev/null 2>&1 || fail "the Docker Compose plugin is not installed:
https://docs.docker.com/compose/install/linux/"
docker info > /dev/null 2>&1 || fail "Docker is installed, but this user can not use it. Start the Docker service, or add
the user to the docker group with 'sudo usermod -aG docker $USER' and log in again."
command -v python3 > /dev/null || fail "python3 is not installed."

if [ "$(docker image inspect --format '{{.Id}}' "$IMAGE" 2> /dev/null)" != "$IMAGE_ID" ]; then
	echo "Loading $IMAGE, this takes a few minutes"
	docker load -i "$here/$IMAGE_FILE"
fi

mkdir -p "$config_dir"
if [ -f "$config" ]; then
	echo "Using the configuration in $config"
else
	echo "Browser players open https://<player>.<domain>. The DNS record *.<domain> must point to this machine."
	domain=$(ask "Domain, e.g. play.example.com")
	[ -n "$domain" ] || fail "a domain is required"
	detected_ip=$(curl -fsS --max-time 5 https://checkip.amazonaws.com 2> /dev/null || true)
	public_ip=$(ask "Public IP address of this machine" "$detected_ip")
	[ -n "$public_ip" ] || fail "the public IP address is required"
	email=$(ask "E-mail for Let's Encrypt certificates, optional")
	server_port=$(ask "Port of vcmiserver on this machine" 3030)
	[[ $server_port =~ ^[0-9]+$ ]] || fail "the port must be a number"

	echo "Enter the browser players. Players with an installed client are not listed."
	players=()
	while true; do
		name=$(ask "Player name as used in the game, empty to finish")
		[ -n "$name" ] || break
		read -rsp "Password of $name for the web login: " password
		echo
		[ -n "$password" ] || fail "the password must not be empty"
		players+=("$name" "$password")
	done
	[ ${#players[@]} -gt 0 ] || fail "at least one player is required"

	# NUL-separated, so that names and passwords may contain any character
	printf '%s\0' "$domain" "$public_ip" "$email" "$server_port" "${players[@]}" | python3 -c '
import json, sys
domain, public_ip, email, server_port, *players = sys.stdin.read().split("\0")[:-1]
config = {
    "domain": domain,
    "publicIp": public_ip,
    "acmeEmail": email,
    "image": "",
    "serverPort": int(server_port),
    "firstMediaPort": 52000,
    "players": [{"name": name, "password": password} for name, password in zip(players[::2], players[1::2])],
}
with open(sys.argv[1], "w") as file:
    json.dump(config, file, indent="\t", ensure_ascii=False)
    file.write("\n")
' "$config"
	chmod 600 "$config"
	echo "Saved the configuration to $config"
fi

# always the image of this package
python3 -c '
import json, sys
with open(sys.argv[1]) as file:
    config = json.load(file)
config["image"] = sys.argv[2]
with open(sys.argv[1], "w") as file:
    json.dump(config, file, indent="\t", ensure_ascii=False)
    file.write("\n")
' "$config" "$IMAGE"

tunnel=$(config_value tunnel)
if [ -n "$tunnel" ] && [ ! -f "$config_dir/tunnel-credentials.json" ]; then
	fail "copy the credentials of Cloudflare Tunnel $tunnel to $config_dir/tunnel-credentials.json.
'cloudflared tunnel create' saves them to ~/.cloudflared/$tunnel.json"
fi

cp "$here/generate.py" "$here/notify-turn.sh" "$config_dir/"
python3 "$config_dir/generate.py" "$config" > /dev/null
# it contains the passwords
chmod 600 "$compose_file"

server_port=$(config_value serverPort)
first_media_port=$(config_value firstMediaPort)
player_count=$(wc -l < "$config_dir/play-links.tsv")
last_media_port=$((first_media_port + player_count - 1))

docker compose -f "$compose_file" up -d --remove-orphans

first_service=$(docker compose -f "$compose_file" ps --services | grep '^client-' | head -n 1)
# Ports published by Docker bypass ufw, but the connection from a container to vcmiserver on the host does not
if ! reaches_server && command -v ufw > /dev/null; then
	answer=$(ask "Allow the containers through ufw to vcmiserver on port $server_port? This runs sudo ufw (y/n)" y)
	if [ "$answer" = y ]; then
		sudo ufw allow from 172.16.0.0/12 to any port "$server_port" proto tcp comment "VCMI browser clients"
	fi
fi
if reaches_server; then
	echo "The browser clients reach vcmiserver on port $server_port."
else
	warn "the browser clients can not reach vcmiserver on port $server_port. Start vcmiserver on this machine,
or allow connections from Docker networks (172.16.0.0/12) to port $server_port in the firewall."
fi

if [ -n "$tunnel" ]; then
	ports="Forward these ports in the router to this machine:
  TCP and UDP $first_media_port-$last_media_port for the video, one port per browser player
  TCP $server_port for installed clients outside of the local network
The web pages go through the Cloudflare Tunnel. Each play link needs a DNS record of the tunnel:
  cloudflared tunnel route dns $tunnel <host name of the link>"
else
	public_ip=$(config_value publicIp)
	while IFS=$'\t' read -r name link; do
		host=${link#https://}
		resolved=$(getent ahostsv4 "$host" | awk 'NR == 1 { print $1 }' || true)
		[ "$resolved" = "$public_ip" ] || warn "$host resolves to '${resolved:-nothing}' instead of $public_ip. Check the DNS record."
	done < "$config_dir/play-links.tsv"
	ports="Open these ports in the firewall of your hosting provider:
  TCP 80 and 443 for the web pages
  TCP and UDP $first_media_port-$last_media_port for the video, one port per browser player
  TCP $server_port for installed clients"
fi

cat << EOF

Browser play is running. Play links:
$(sed 's/\t/: /' "$config_dir/play-links.tsv")

$ports

vcmiserver on this machine must be built from commit ${IMAGE#*:} and use the same mods.
Turn notifications with the play link: start it with --on-turn-start $config_dir/notify-turn.sh
To change the players, edit $config and run this script again.
EOF
