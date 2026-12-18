#!/bin/sh
# MasterMix (NINE HANDS | DSP) : compilation locale macOS (binaire universel), résultat dans dist/MasterMix.vst3
#   ./build_macos.sh            compile
#   ./build_macos.sh install    compile puis copie dans ~/Library/Audio/Plug-Ins/VST3
set -e
cd "$(dirname "$0")"
cmake -B build -DCMAKE_BUILD_TYPE=Release -DCMAKE_OSX_ARCHITECTURES="arm64;x86_64"
cmake --build build --config Release --parallel 4
mkdir -p dist && rm -rf dist/MasterMix.vst3
B=build/MasterMix_artefacts/Release/VST3/MasterMix.vst3; [ -e "$B" ] || B=build/MasterMix_artefacts/VST3/MasterMix.vst3
codesign --force --deep --sign - "$B"
ditto "$B" dist/MasterMix.vst3
echo "OK : dist/MasterMix.vst3"
if [ "$1" = "install" ]; then mkdir -p ~/Library/Audio/Plug-Ins/VST3 && ditto dist/MasterMix.vst3 ~/Library/Audio/Plug-Ins/VST3/MasterMix.vst3 && echo "Installé dans ~/Library/Audio/Plug-Ins/VST3"; fi
