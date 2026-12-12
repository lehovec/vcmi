#!/usr/bin/env bash
# Builds the image and packs it with install.sh into dist/vcmi-browser-play-<commit>.tar for the machine that hosts
# the browser players. Arguments are passed to build-image.sh. See README.md.
set -euo pipefail

here=$(cd "$(dirname "$0")" && pwd)
dist="$here/dist"

"$here/build-image.sh" "$@"

# shellcheck source=/dev/null
. "$dist/image.env"
name="vcmi-browser-play-${IMAGE#*:}"

# the image is already compressed
tar -cf "$dist/$name.tar" --transform "s,^,$name/," \
	-C "$here" install.sh generate.py notify-turn.sh players.example.json README.md \
	-C "$dist" image.env "$IMAGE_FILE"

echo "Packed $dist/$name.tar"
echo "On the target machine: tar -xf $name.tar && $name/install.sh"
