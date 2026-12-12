#!/bin/sh
# Command for `vcmiserver --on-turn-start`: sends an ntfy notification to the topic of the player.
# Arguments: player name, color, day, online or offline, notification topic, event (turn, battle, battle-move or reminder)
# and the attacker of a battle or the whole hours the game has waited, for a reminder. A server older than these events
# passes only the first five.
# A browser player listed in play-links.tsv next to this script gets their play link with the notification.
# NTFY_URL selects the ntfy server, https://ntfy.sh by default. QUIET_HOURS, 22-8 by default, are the hours of the day
# without reminders, e.g. 23-7; empty for none.
set -eu

name="$1"
day="$3"
status="$4"
topic="$5"
event="${6:-turn}"
detail="${7:-}"
url="${NTFY_URL:-https://ntfy.sh}/$topic"
quiet="${QUIET_HOURS-22-8}"

if [ "$event" = reminder ] && [ -n "$quiet" ]; then
	hour=$(date +%-H)
	from="${quiet%-*}"
	to="${quiet#*-}"
	if [ "$from" -le "$to" ]; then
		[ "$hour" -ge "$from" ] && [ "$hour" -lt "$to" ] && exit 0
	else
		{ [ "$hour" -ge "$from" ] || [ "$hour" -lt "$to" ]; } && exit 0
	fi
fi

case "$event" in
	battle) message="Day $day: $detail attacks you, $name" ;;
	battle-move) message="Day $day: your move in the battle against $detail, $name" ;;
	reminder) message="Day $day: the game has been waiting for you for $detail h, $name" ;;
	*) message="Day $day: your turn, $name" ;;
esac

link=$(awk -F '\t' -v name="$name" '$1 == name { print $2; exit }' "$(dirname "$0")/play-links.tsv" 2>/dev/null || true)

if [ -n "$link" ]; then
	# a browser client stays online while nobody watches it
	curl -fsS -H "Title: VCMI" -H "Click: $link" -d "$message" "$url" > /dev/null
elif [ "$status" = "offline" ]; then
	curl -fsS -H "Title: VCMI" -d "$message" "$url" > /dev/null
fi
