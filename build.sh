#!/bin/bash
# Hazeltape by PHANTOMWAVS - builds AU + VST3 + Standalone on this Mac and installs
# them into ~/Library/Audio/Plug-Ins (your user plugin folder).
# Uses the shared JUCE copy in ~/PHANTOMWAVS/DrumGirth/JUCE and cmake from ~/plugin-build-env.
set -e
cd "$(dirname "$0")"

if pgrep -xq "Live"; then
  echo "Ableton Live is open. Close it first - the build is heavy and Live has to rescan after."
  exit 1
fi

CMAKE="$HOME/plugin-build-env/bin/cmake"
JUCE_DIR="$(cd .. && pwd)/DrumGirth/JUCE"
[ -x "$CMAKE" ] || { echo "cmake not found at $CMAKE"; exit 1; }
[ -d "$JUCE_DIR" ] || { echo "JUCE not found at $JUCE_DIR"; exit 1; }

"$CMAKE" -B build -DCMAKE_BUILD_TYPE=Release -DHZ_JUCE_DIR="$JUCE_DIR" -DCMAKE_OSX_ARCHITECTURES=arm64
"$CMAKE" --build build --config Release --target Hazeltape_AU Hazeltape_VST3 Hazeltape_Standalone -j "$(sysctl -n hw.ncpu)"

OUT=build/Hazeltape_artefacts/Release
PLUG="$HOME/Library/Audio/Plug-Ins"
mkdir -p "$PLUG/Components" "$PLUG/VST3" "$HOME/Applications"
rm -rf "$PLUG/Components/Hazeltape.component" "$PLUG/VST3/Hazeltape.vst3"
ditto "$OUT/AU/Hazeltape.component" "$PLUG/Components/Hazeltape.component"
ditto "$OUT/VST3/Hazeltape.vst3"    "$PLUG/VST3/Hazeltape.vst3"
ditto "$OUT/Standalone/Hazeltape.app" "$HOME/Applications/Hazeltape.app"
for b in "$PLUG/Components/Hazeltape.component" "$PLUG/VST3/Hazeltape.vst3" "$HOME/Applications/Hazeltape.app"; do
  codesign --force --deep -s - "$b" >/dev/null 2>&1 || true
done

# Make macOS notice the new Audio Unit right away.
killall -9 AudioComponentRegistrar 2>/dev/null || true

echo ""
echo "Installed:"
ls -d "$PLUG/Components/Hazeltape.component" "$PLUG/VST3/Hazeltape.vst3" "$HOME/Applications/Hazeltape.app"
echo "In Live: Plug-Ins > Audio Units (or VST3) > PHANTOMWAVS > Hazeltape."
