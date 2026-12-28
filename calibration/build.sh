#!/usr/bin/env bash
# Run under WSL. Do not reuse the reader's SDK config or its build tree.
set -euo pipefail
src="$(cd "$(dirname "$0")" && pwd)"
root="$(dirname "$src")"
out="$root/build/reader-cal"
mkdir -p "$out"
export PATH="$HOME/esp/pybin:$PATH"
if [[ -d "$HOME/esp/libusb" ]]; then
    usb="$(find "$HOME/esp/libusb" -name libusb-1.0.so.0 -print -quit)"
    export LD_LIBRARY_PATH="$(dirname "$usb"):${LD_LIBRARY_PATH:-}"
fi
if [[ -z "${IDF_PATH:-}" ]]; then
    . "$HOME/esp/esp-idf-v5.5.4/export.sh" >/dev/null
fi
export IDF_COMPONENT_MANAGER=0
export IDF_TARGET=esp32s3
key="$(cat "$src/sdkconfig.defaults" "$IDF_PATH/tools/cmake/version.cmake" | sha256sum | cut -c1-16)"
work="$HOME/.cache/watch206-cal/$key"
mkdir -p "$work"
echo "Staging in $work"
mkdir -p "$work/main"
rsync -a "$src/main/" "$work/main/"
mkdir -p "$work/ui"
rsync -a "$root"/ui/{*.h,*.inc,apps.c,shell.c,metric_17.c,metric_28.c} "$work/ui/"
rsync -a "$src/CMakeLists.txt" "$src/sdkconfig.defaults" "$work/"
cd "$work"
model_sha="$(sha256sum "$root/sim/timing.inc" | cut -d' ' -f1)"
python "$src/prepare.py" main/assets.h
python - "$root/local/lvgl-idf.zip" <<'PY'
import sys, zipfile, hashlib, pathlib
p = pathlib.Path(sys.argv[1])
if hashlib.sha256(p.read_bytes()).hexdigest() != '95bd2126bdcc8ccd3407eff7c9e76687e41a8a4312bac1538b3d644b461c07fb':
    sys.exit('Expected the unmodified LVGL 9.5.0 archive from tools/sim-build.ps1')
if not pathlib.Path('lvgl/.ready').exists():
    with zipfile.ZipFile(p) as z:
        z.extractall('lvgl', [n for n in z.namelist() if n.startswith('src/') or n in ['lvgl.h','lvgl_private.h','lv_version.h']])
    pathlib.Path('lvgl/.ready').touch()
PY
cmake -S main -B host -G Ninja >"$out/host.log"
cmake --build host -j 8 >>"$out/host.log" 2>&1 || { tail -n 18 "$out/host.log" | cut -c1-240; exit 1; }
timeout 15 host/render_check | tee "$out/host.txt"
idf.py build >build-raw.log 2>&1 || { tail -n 35 build-raw.log | cut -c1-260; exit 1; }
# IDF prints generic flash instructions even for RAM apps. They do not apply here.
sed '/^Project build complete/,$d' build-raw.log >"$out/build.log"
grep -E 'Generated .+\.bin|successfully created' "$out/build.log" || true
xtensa-esp32s3-elf-nm --defined-only build/watch206_ram.elf > symbols.txt
grep -q ' T bootloader_flash_unlock$' symbols.txt
if grep -E ' (esp_flash_(write|erase_region|erase_chip)|esp_partition_(write|erase_range)|esp_ota_.*|nvs_.*|bootloader_flash_unlock_default)$' symbols.txt; then
    echo "Unexpected persistent-storage API in RAM benchmark" >&2
    exit 1
fi
cp build/watch206_ram.{bin,elf,map} sdkconfig "$out/"
sha256sum build/watch206_ram.bin | cut -d' ' -f1 > "$out/watch206_ram.bin.sha256"
echo "$model_sha" > "$out/timing.inc.sha256"
python "$src/reader.py" check
