#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")"
target=${1:-all}
bundles=(panel/NMGopFB.kext agdc/NVRMAGDC.kext)
case "$target" in
  all)
    work=$(mktemp -d "$RUNNER_TEMP/ogkm.XXXXXX")
    export OGKM="$work/ogkm-620.70.06"
    NM_PREPARE_ONLY=1 NV_VERSION=620.70.06 bash NullMoth/build/build_rm620.sh "$work" "$PWD/nvidia-src"
    test -s "$OGKM/src/nvidia/_out/Darwin_x86_64/compile_cmds.sh"
    bundles+=(render/NVRMFB.kext accel/15/NVAccel.kext accel/26/NVAccel.kext)
    ;;
  panel) ;;
  *) exit 2 ;;
esac
bash build-phase1.sh "$target"
dirs=(phase1-build.*/)
[[ ${#dirs[@]} == 1 && -d "${dirs[0]}" ]]
root=$PWD
cd "${dirs[0]}"
for k in "${bundles[@]}"; do
  plutil -lint "$k/Contents/Info.plist"
  bin="$k/Contents/MacOS/$(basename "$k" .kext)"
  xcrun lipo "$bin" -verify_arch x86_64
  file "$bin"
  shasum -a 256 "$bin" >> SHA256SUMS
done
cp -R "$root/licenses" licenses
COPYFILE_DISABLE=1 tar -czf "$root/phase1.tar.gz" SHA256SUMS licenses "${bundles[@]}"
