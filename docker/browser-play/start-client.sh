#!/bin/sh
# Starts the VCMI client with the settings that streaming needs. Other settings, such as server.deviceId, are kept.
set -eu

: "${VCMI_PLAYER_NAME:?}"
: "${VCMI_SERVER_HOST:?}"
: "${VCMI_SERVER_PORT:?}"

config="$HOME/.config/vcmi"
settings="$config/settings.json"
mkdir -p "$config"
[ -s "$settings" ] || echo '{}' > "$settings"

# the client only reads the active mods from its own config directory
if [ -f /opt/vcmi-host/modSettings.json ]; then
	cp /opt/vcmi-host/modSettings.json "$config/modSettings.json"
fi

# X, openbox and PulseAudio start in parallel with this script. Their sockets survive a container restart, so
# check that each answers. Without openbox the window does not follow screen size changes, without PulseAudio
# SDL falls back to ALSA and there is no sound.
until xdotool getdisplaygeometry > /dev/null 2>&1; do sleep 0.5; done
until xprop -root _NET_SUPPORTING_WM_CHECK 2> /dev/null | grep -q 'window id'; do sleep 0.5; done
until pactl info > /dev/null 2>&1; do sleep 0.5; done

jq --arg name "$VCMI_PLAYER_NAME" --arg host "$VCMI_SERVER_HOST" --argjson port "$VCMI_SERVER_PORT" '
	.general.playerName = $name
	| .general.multiPlayerNames = []
	| .general.audioMuteFocus = false
	| .server.remoteHostname = $host
	| .server.remotePort = $port
	| .video.fullscreen = false
	| .video.resolution.scaling = 0
	| .video.targetfps = 30
	| .video.vsync = false
	| .video.cursor = "hardware"
	| .video.showIntro = false
' "$settings" > "$settings.tmp"
mv "$settings.tmp" "$settings"

exec /usr/bin/vcmiclient --nointro
