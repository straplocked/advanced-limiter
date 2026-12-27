#!/usr/bin/env bash
# Captures the documentation images of the running plugin in docs/images.
#
# Runs the real editor + processor (tests/DocShotHost.cpp, target
# AdvancedLimiterDocShotHost) on a private Xvfb display, feeds it a synthetic
# drum loop and grabs the screen with ImageMagick `import` (stills) and ffmpeg
# x11grab (GIF).
#
# Usage: tools/capture_screenshots.sh [build-dir] [out-dir]
# Needs: a build with -DADVANCED_LIMITER_BUILD_TESTS=ON (then
#        `cmake --build <build-dir> --target AdvancedLimiterDocShotHost`),
#        Xvfb, xdotool, ImageMagick and ffmpeg.
set -euo pipefail
cd "$(dirname "$0")/.."
host="${1:-build}/tests/AdvancedLimiterDocShotHost"
out="${2:-docs/images}"
[ -x "$host" ] || { echo "missing $host (build target AdvancedLimiterDocShotHost)"; exit 1; }
mkdir -p "$out"
work="$(mktemp -d)"
W=1056 H=726

export DISPLAY=:$((90 + RANDOM % 100)) HOME="$work" DOC_SHOT_SECONDS=60
Xvfb "$DISPLAY" -screen 0 ${W}x${H}x24 -nolisten tcp >/dev/null 2>&1 &
xvfb_pid=$!
host_pid=
trap 'kill $host_pid $xvfb_pid 2>/dev/null || true; rm -rf "$work"' EXIT
sleep 1

start() { printf '%s\n' "$@" > "$work/scene"; "$host" "$work/scene" >/dev/null 2>&1 & host_pid=$!; xdotool mousemove $((W - 1)) $((H - 1)); }
stop() { kill $host_pid; wait $host_pid 2>/dev/null || true; host_pid=; }
shot() { sleep "$2"; import -window root "$out/$1.png"; echo "  $out/$1.png"; }

echo "capturing:"
start input_gain=6 loudness_target=3
shot plugin-screenshot 11
ffmpeg -loglevel error -y -f x11grab -framerate 12 -video_size ${W}x${H} -t 4 -i "$DISPLAY" \
    -c:v libx264rgb -crf 0 -preset ultrafast "$work/display.mkv"
ffmpeg -loglevel error -y -i "$work/display.mkv" \
    -vf "scale=800:-1:flags=lanczos,split[a][b];[a]palettegen=max_colors=96:stats_mode=diff[p];[b][p]paletteuse=dither=none:diff_mode=rectangle" \
    "$out/scrolling-display.gif"
echo "  $out/scrolling-display.gif"
stop

start input_gain=3 meter_scale=6 loudness_target=6 loudness_custom=-10
shot loudness-scale 11
stop

DOC_SHOT_CHANNELS=12 start input_gain=3 transient_link_all=30 release_link_all=60 meter_scale=2
shot surround-link 11
stop

start input_gain=6 compact_mode=1
shot compact-mode 6
convert "$out/compact-mode.png" -crop ${W}x252+0+0 +repage "$out/compact-mode.png"
stop

# On a display and with a setting of its own
printf 'input_gain=6\nloudness_target=3\n' > "$work/scene"
libs/pfs-core/tools/capture_text_size.sh "$host" "$work/scene" "$out/text-size.png" $W $H 1028 20

echo "done"
