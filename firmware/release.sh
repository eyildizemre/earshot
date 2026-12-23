#!/usr/bin/env bash
# SPDX-FileCopyrightText: 2026 Emre Yıldız
# SPDX-License-Identifier: GPL-3.0-only
#
# Builds the firmware, copies the image to the update server and checks that
# it is served intact. Then prints the command that announces it, to run on
# the VPS in ~/earshot (server/README.md, "Releasing firmware").
set -euo pipefail
cd "$(dirname "$0")"

version=$(sed -n 's/^constexpr char FW_VERSION\[\] = "\(.*\)";$/\1/p' src/version.h)
[[ -n $version ]] || { echo "no FW_VERSION in src/version.h" >&2; exit 1; }
url="https://earshot-ota.eyildizemre.com/earshot-$version.bin"
image=.pio/build/node/firmware.bin

# The checks add a query string, so they reach nginx instead of Cloudflare's
# cache, and never leave a cached 404 under the name the nodes will fetch.
fresh() { echo "$url?check=$(date +%s%N)"; }

# An image, once served, is never replaced: nodes and Cloudflare's cache
# know it by its name.
if curl -fsI -o /dev/null "$(fresh)"; then
  echo "$version is already on the server: raise FW_VERSION in src/version.h" >&2
  exit 1
fi

pio run
hash=$(sha256sum "$image" | cut -d' ' -f1)
scp "$image" "vps:earshot/ota/earshot-$version.bin"
served=$(curl -fsS "$(fresh)" | sha256sum | cut -d' ' -f1)
[[ $served == "$hash" ]] || { echo "the server serves a different file for $version" >&2; exit 1; }

cat <<EOT
earshot-$version.bin is served intact. Announce it on the VPS, in ~/earshot:

read -rsp 'control password: ' P; echo
sudo docker compose exec mosquitto mosquitto_pub --ws -h localhost -p 9001 -u control -P "\$P" -q 1 -r -t ota/latest -m '{"version": "$version", "sha256": "$hash"}'
unset P
EOT
