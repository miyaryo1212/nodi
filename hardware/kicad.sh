#!/bin/sh
# SPDX-License-Identifier: CERN-OHL-P-2.0
#
# Run a command from the official KiCad docker image with this repository
# mounted at the same path, e.g.
#
#     hardware/kicad.sh kicad-cli version
#     hardware/kicad.sh python3 hardware/gen/gen_pcb.py
#
# The container starts with KiCad's stock library tables, so that checks
# which compare against the standard libraries work.
#
# If KiCad 10 is installed locally, KICAD_NATIVE=1 runs the command directly.
set -eu
IMAGE="${KICAD_IMAGE:-kicad/kicad:10.0}"
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
if [ "${KICAD_NATIVE:-0}" = "1" ]; then
    exec "$@"
fi
exec docker run --rm --user "$(id -u):$(id -g)" -e HOME=/tmp/kicad-home \
    -v "$ROOT:$ROOT" -w "$PWD" "$IMAGE" sh -c '
        config="$HOME/.config/kicad/$(kicad-cli version | cut -d. -f1).0"
        mkdir -p "$config"
        cp /usr/share/kicad/template/sym-lib-table "$config/"
        cp /usr/share/kicad/template/fp-lib-table "$config/"
        exec "$@"' sh "$@"
