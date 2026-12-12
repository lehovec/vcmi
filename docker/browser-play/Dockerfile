# syntax=docker/dockerfile:1.7-labs
# VCMI client inside Neko, streamed to a browser over WebRTC, with the game files. Built by build-image.sh, see README.md.
# Build contexts: the repository root, `gamedata` with the VCMI data directory (Data, Maps, Mp3, Mods),
# `gameconfig` with the modSettings.json that selects the active mods.

ARG NEKO_VERSION=3.2.0

FROM debian:trixie AS build

RUN apt-get update && apt-get install -y --no-install-recommends \
	ca-certificates ccache cmake g++ ninja-build pkg-config \
	libsdl2-dev libsdl2-image-dev libsdl2-mixer-dev libsdl2-ttf-dev \
	libavcodec-dev libavformat-dev libavutil-dev libswresample-dev libswscale-dev \
	libboost-dev libboost-filesystem-dev libboost-program-options-dev \
	libluajit-5.1-dev liblzma-dev libminizip-dev libsquish-dev libtbb-dev zlib1g-dev \
	&& rm -rf /var/lib/apt/lists/*

# without docker/, so that editing the files next to this Dockerfile does not rebuild VCMI
COPY --exclude=docker . /src

RUN --mount=type=cache,target=/root/.cache/ccache \
	cmake -S /src -B /build -G Ninja \
		-DCMAKE_BUILD_TYPE=Release \
		-DCMAKE_INSTALL_PREFIX=/usr \
		-DENABLE_CCACHE=ON \
		-DENABLE_DISCORD=OFF \
		-DENABLE_EDITOR=OFF \
		-DENABLE_GITVERSION=OFF \
		-DENABLE_LAUNCHER=OFF \
		-DENABLE_LOBBY=OFF \
		-DENABLE_MMAI=OFF \
		-DENABLE_SDL3=OFF \
		-DENABLE_SERVER=OFF \
		-DENABLE_TEST=OFF \
	&& nice -n 19 cmake --build /build \
	&& DESTDIR=/stage cmake --install /build

# Debian packages that provide the shared libraries of the installed binaries
RUN set -eu; \
	libdir=$(dirname "$(find /stage -name 'libvcmi*.so*' | head -n 1)"); \
	find /stage -type f \( -perm -u+x -o -name '*.so*' \) -exec env LD_LIBRARY_PATH="$libdir" ldd {} + 2>/dev/null \
		| awk '$2 == "=>" && $3 ~ /^\// { print $3 }' | grep -v '^/stage/' | sort -u > /tmp/libs.txt; \
	{ cat /tmp/libs.txt; xargs -r realpath < /tmp/libs.txt; } | sort -u | xargs -r dpkg -S 2>/dev/null \
		| cut -d: -f1 | sort -u > /runtime-packages.txt || true; \
	test -s /runtime-packages.txt

FROM ghcr.io/m1k1o/neko/base:${NEKO_VERSION}

COPY --from=build /runtime-packages.txt /tmp/runtime-packages.txt
RUN apt-get update && apt-get install -y --no-install-recommends jq openbox x11-utils $(cat /tmp/runtime-packages.txt) \
	&& rm -rf /var/lib/apt/lists/* /tmp/runtime-packages.txt

# before the VCMI files, so that a VCMI rebuild does not copy the game files again
COPY --from=gamedata --exclude=Saves --exclude=tmp . /opt/h3/vcmi/
COPY --from=gameconfig modSettings.json /opt/vcmi-host/modSettings.json

COPY --from=build /stage/usr /usr
COPY docker/browser-play/xorg.conf /etc/neko/xorg.conf
COPY docker/browser-play/openbox.xml /etc/neko/openbox.xml
COPY docker/browser-play/supervisord/vcmi.conf /etc/neko/supervisord/vcmi.conf
COPY --chmod=755 docker/browser-play/start-client.sh /usr/local/bin/vcmi-start-client

# Named volumes copy the ownership of these directories on first use
RUN install -d -o neko -g neko /home/neko/.config/vcmi /home/neko/.local/share/vcmi

ENV XDG_DATA_DIRS=/opt/h3:/usr/share

ARG VCMI_COMMIT=unknown
LABEL org.opencontainers.image.revision=$VCMI_COMMIT
