#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")"
root=$PWD
[[ $(uname -s) == Darwin ]] || { echo "Requires macOS with Xcode and Kernel.framework" >&2; exit 1; }
xcrun --sdk macosx --show-sdk-path
out=$(mktemp -d "$root/phase1-build.XXXXXXXX")
echo "Output: $out"
export MACOSX_DEPLOYMENT_TARGET=15.5 MINVER=15.5
export NM_VIRTIO_SRC="$root/VirtioGPU/src"
bash NullMoth/kexts/NMGopFB/build.sh "$out/panel" "$MINVER"
bash NullMoth/build/build_agdc.sh "$root/NullMoth/kexts/NVRMAGDC" "$out/agdc"
plist="$out/panel/NMGopFB.kext/Contents/Info.plist"
[[ $(/usr/libexec/PlistBuddy -c 'Print :IOKitPersonalities:NMGopFB-AMD:IOPCIMatch' "$plist") == 0x10501af4 ]]
[[ ${1:-} != panel ]] || exit 0
: "${OGKM:?Set OGKM to the prepared NVIDIA 620.70.06 tree}"
test -s "$OGKM/src/nvidia/_out/Darwin_x86_64/compile_cmds.sh" || { echo 'Prepare OGKM Darwin objects first' >&2; exit 1; }
bash NullMoth/build/fb_build.sh "$root/NullMoth/kexts" "$out/render"
bash NullMoth/build/accel_build_all.sh "$root/NullMoth/kexts/NVRM" "$out/accel"
echo "Unsigned test builds only. No system files changed."
