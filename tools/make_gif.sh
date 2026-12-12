#!/usr/bin/env bash
# Renders the documentation screenshots and stitches the frame sequence into a GIF.
# Usage: tools/make_gif.sh [build-dir] [out-dir]
# Needs: a build with -DADVANCED_LIMITER_BUILD_TESTS=ON, ffmpeg, and xvfb-run on headless Linux.
set -euo pipefail
build="${1:-build}"
out="${2:-docs/images}"
mkdir -p "$out"
out="$(cd "$out" && pwd)"
runner=()
if [ -z "${DISPLAY:-}" ] && command -v xvfb-run >/dev/null; then runner=(xvfb-run -a); fi
ADVANCED_LIMITER_SHOT_DIR="$out" "${runner[@]}" "$build/tests/AdvancedLimiterTests" screenshots
ffmpeg -loglevel error -y -framerate 10 -i "$out/frames/frame_%03d.png" \
    -vf "scale=800:-1:flags=lanczos,split[a][b];[a]palettegen=max_colors=96[p];[b][p]paletteuse=dither=bayer:bayer_scale=4" \
    "$out/loudness-target.gif"
rm -rf "$out/frames"
echo "wrote $out/editor-loudness-target.png and $out/loudness-target.gif"
