#!/bin/sh
# Render the PlantUML/C4 diagrams in docs/diagrams/ to SVG, using Docker.
# Usage: scripts/render-diagrams.sh [file.puml ...]   (default: all)
set -eu

IMAGE="plantuml/plantuml:1.2026.9"

repo_root=$(cd "$(dirname "$0")/.." && pwd)
cd "$repo_root"

if [ "$#" -eq 0 ]; then
    set -- docs/diagrams/*.puml
fi

# Run as the calling user so the SVGs aren't owned by root.
# -failfast2 stops on syntax errors before rendering anything.
docker run --rm \
    --user "$(id -u):$(id -g)" \
    --network none \
    -v "$repo_root:/work" \
    -w /work \
    "$IMAGE" \
    -tsvg -failfast2 "$@"
