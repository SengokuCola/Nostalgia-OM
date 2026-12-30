#!/usr/bin/env bash
set -euo pipefail
ulimit -c 0
cd "$(dirname "$0")"
here=$PWD
SQ=$(realpath "${OM3_SYSROOT:?Set OM3_SYSROOT to an extracted OM-3 A53 root filesystem}")
tmp=$(mktemp -d)
trap 'rm -rf -- "$tmp"' EXIT
cp -R src/. "$tmp/"
mkdir "$tmp/compact_font" "$tmp/package"
cp fonts.py "$tmp/"
cp compact.py "$tmp/compact_font/convert.py"
cd "$tmp"
python3 fonts.py
python3 compact_font/convert.py
arm-linux-gnueabihf-gcc -I. -mcpu=cortex-m3 -mthumb -mfloat-abi=soft -mno-unaligned-access -ffreestanding -Os -Wall -fno-pic -fno-pie -nostdlib -Wl,--build-id=none -Wl,-T,nex_patch_m3.ld -o nex_patch_m3.elf nex_patch_m3.c
arm-linux-gnueabihf-objcopy -O binary -j .text nex_patch_m3.elf nex_patch_m3.bin
arm-linux-gnueabihf-objdump -d nex_patch_m3.elf > asm.txt
grep -q '00038800 <_patch_entry>:' asm.txt
grep -E '38804:.*<wl_send_hook>' asm.txt
python3 - <<'PY'
from pathlib import Path
data = Path('nex_patch_m3.bin').read_bytes()
assert 0 < len(data) <= 0x5c0
Path('airdrop_assets.h').write_text('static const uint8_t PATCH_M3[] = {' +
                                    ','.join(map(str, data)) + '};\n')
PY
cc=arm-linux-gnueabihf-gcc
headers=(-idirafter /usr/include/"$(gcc -dumpmachine)")
link=(-L"$SQ/usr/lib" -L"$SQ/lib" -Wl,--gc-sections,--allow-shlib-undefined,--build-id=none
      -Wl,-rpath,/usr/lib -Wl,--dynamic-linker=/lib/ld-linux-armhf.so.3)
libs=(-l:libssl.so.1.1 -l:libcrypto.so.1.1 -l:libz.so.1.2.11 -l:libm.so.6 -l:libpthread.so.0 -l:libdl.so.2 -l:libc.so.6 -l:ld-linux-armhf.so.3)
flags=(-Os -ffunction-sections -fdata-sections -fno-unwind-tables -fno-asynchronous-unwind-tables -I.)
$cc "${flags[@]}" "${headers[@]}" -Wall -nostartfiles airdrop_ui.c identity.c "${link[@]}" "${libs[@]}" -o package/airdrop_ui
$cc -Os -mcpu=cortex-a53 -mfloat-abi=hard -nodefaultlibs "$here/../film-engine/a53send.c" "${link[@]}" -l:libisyscomm.so -l:libc.so.6 -l:ld-linux-armhf.so.3 -lgcc -o package/a53send
arm-linux-gnueabihf-strip package/{airdrop_ui,a53send}
for file in package/*; do
    arm-linux-gnueabihf-readelf -V "$file" > versions
    if grep -E 'GLIBC_2\.(2[6-9]|[3-9][0-9])' versions; then exit 1; fi
done
rc=0
out=$(qemu-arm-static -L "$SQ" package/airdrop_ui 2>&1) || rc=$?
echo "$out"
[[ $rc == 1 && $out == "ADUI: missing pool_bus arg" ]]
python3 -B "$here/tests/exit.py" "$tmp"
for f in "$here"/tests/{identity,test_ack_queue,test_transfer,test_upload_ui,stage61}.c ./exit_test.c; do
    echo "Testing ${f##*/}"
    wrap=()
    if [[ $f == */stage61.c ]]; then wrap=(-Wl,--wrap=realloc,--wrap=usleep,--wrap=clock_gettime); fi
    gcc "${wrap[@]}" "${flags[@]}" -Wl,--gc-sections "$f" identity.c -pthread -lssl -lcrypto -lz -lm -o host
    timeout 100 ./host
    $cc "${flags[@]}" "${headers[@]}" "${wrap[@]}" -nodefaultlibs "$f" identity.c "${link[@]}" "${libs[@]}" -lgcc -o arm
    timeout 150 qemu-arm-static -L "$SQ" ./arm
    if [[ $f == ./exit_test.c ]]; then
        PYTHONPATH="$here" python3 -B - <<'PY'
from pathlib import Path
from read_log import records
a,b = [next(records(Path(p).read_bytes())) for p in ('normal.bin','timeout.bin')]
assert a.pop('exit_status') == 9 and b.pop('exit_status') == (128 | 5)
assert b.pop('exit_64ms') >= 23
a.pop('exit_64ms')
assert a == b and a['result'] == 'DONE' and a['hint_mask'] == 3
print('EXIT_LOG_OK')
PY
    fi
done
cp "$here/run_adui.sh" package/
tar --blocking-factor=1 --format=ustar --owner=0 --group=0 --numeric-owner --mode=755 --mtime=@0 \
    -cf module.tar -C package airdrop_ui a53send run_adui.sh
python3 "$here/pack.py" module.tar AIRDROP.DAT
echo "8695ab17971d2cfe7b669629a5008ca46fe31e849a4c3d3678973eaa6bdf0fee  nex_patch_m3.bin" | sha256sum -c -
cp AIRDROP.DAT "$here/"
python3 -B "$here/verify.py" --pin
sha256sum AIRDROP.DAT nex_patch_m3.bin
