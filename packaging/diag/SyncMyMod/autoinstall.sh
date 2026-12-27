#!/bin/sh

PACKAGE_VERSION="1.0.0-ag-20261214A"
SCRIPT_DIR="${0%/*}"
USB_ROOT_DIR="${SCRIPT_DIR%/*}"
STAMP=$(date +"%Y%m%d_%H%M%S")
OUT="${USB_ROOT_DIR}/FordBetterPlay-AppleGoogle-Diag-${STAMP}"
REPORT="${OUT}/REPORT.txt"

mkdir -p "${OUT}/pps" "${OUT}/process" 2>/dev/null

log() {
    echo "$1" >> "${REPORT}" 2>/dev/null
}

popup() {
    echo "$1" > /tmp/popup.txt 2>/dev/null
    /fs/rwdata/dev/utserviceutility popup /tmp/popup.txt >/dev/null 2>&1
    log ">> $1"
}

read_pps() {
    _src="$1"
    _dst="$2"
    : > "${_dst}" 2>/dev/null
    cat "${_src}" > "${_dst}" 2>/dev/null &
    _pid=$!
    sleep 1
    kill -9 "${_pid}" 2>/dev/null
    wait "${_pid}" 2>/dev/null
}

copy_bounded() {
    _src="$1"
    _dst="$2"
    [ -f "${_src}" ] || return 0
    _size=$(wc -c < "${_src}" 2>/dev/null)
    [ -n "${_size}" ] || _size=0
    if [ "${_size}" -le 8388608 ]; then
        cp "${_src}" "${_dst}" 2>/dev/null
        log "copied ${_src} (${_size} bytes)"
    else
        log "skipped ${_src} (${_size} bytes)"
    fi
}

{
    echo "FordBetterPlay Apple/Google diagnostic"
    echo "package=${PACKAGE_VERSION}"
    echo "started=${STAMP}"
    echo "date=$(date)"
    echo "build=$(cat /etc/version 2>/dev/null)"
    echo "uname=$(uname -a 2>&1)"
} > "${REPORT}" 2>/dev/null

popup "FBP DYNAMIC DIAG: keep navigation running"
pidin ar > "${OUT}/process/pidin-ar.txt" 2>&1
printf 'guidance\nguidance_maneuver\n' > "${OUT}/pps/list.txt"

copy_bounded /fs/rwdata/fbp/trace.log "${OUT}/trace-before.log"
copy_bounded /fs/rwdata/fbp/apple-delta.log "${OUT}/apple-delta-before.log"
copy_bounded /fs/rwdata/fbp/navd.out "${OUT}/navd.out"
copy_bounded /fs/rwdata/fbp/installed-version "${OUT}/installed-version.txt"
copy_bounded /fs/rwdata/fbp/profile "${OUT}/profile.txt"
copy_bounded /fs/rwdata/fbp/navd.lock "${OUT}/navd.lock.txt"
copy_bounded /fs/rwdata/fbp/state/version "${OUT}/state-version.txt"
copy_bounded /fs/rwdata/fbp/state/installed-files.txt "${OUT}/installed-files.txt"
copy_bounded /fs/mp/etc/installed_mods.txt "${OUT}/installed_mods.txt"
copy_bounded /fs/tmpfs/status "${OUT}/fmods-status.txt"
copy_bounded /fs/mp/etc/mm/iap2_device_static.cfg "${OUT}/iap2_device_static.cfg"
copy_bounded /tmp/iap2_device.cfg "${OUT}/tmp-iap2_device.cfg"
copy_bounded /fs/mp/scripts/startup_gf.sh "${OUT}/startup_gf.sh"
ls -la /fs/rwdata/fbp > "${OUT}/fbp-root.txt" 2>&1

_i=0
while [ "${_i}" -lt 8 ]; do
    _i=$((_i + 1))
    popup "FBP DYNAMIC DIAG: PPS ${_i}/8"
    read_pps /pps/services/multimedia/ipod-cp/guidance \
        "${OUT}/pps/guidance_${_i}.txt"
    read_pps /pps/services/multimedia/ipod-cp/guidance_maneuver \
        "${OUT}/pps/guidance_maneuver_${_i}.txt"
    sleep 1
done

popup "FBP DYNAMIC DIAG: capture final trace"
sleep 3
copy_bounded /fs/rwdata/fbp/trace.log "${OUT}/trace.log"
copy_bounded /fs/rwdata/fbp/apple-delta.log "${OUT}/apple-delta.log"
pidin ar > "${OUT}/process/pidin-ar-after.txt" 2>&1

awk '
    /BEGIN FORDBETTERPLAY ENTRYPOINT/ { active = 1 }
    active { print }
    /END FORDBETTERPLAY ENTRYPOINT/ { active = 0 }
' /fs/mp/scripts/startup_gf.sh > "${OUT}/startup-fbp-block.txt" 2>&1
awk '
    /^\[guidance\]/ { f = 1 }
    /^\[/ && !/^\[guidance\]/ && !/^\[gdisplay\]/ { if (f) f = 0 }
    /^\[gdisplay\]/ { f = 1 }
    f { print }
' /fs/mp/etc/mm/iap2_device_static.cfg > "${OUT}/iap2-guidance-sections.txt" 2>&1

log "files:"
ls -la "${OUT}" "${OUT}/pps" "${OUT}/process" >> "${REPORT}" 2>&1
sync
echo "DONE" > "${USB_ROOT_DIR}/FORD_BETTERPLAY_AG_DIAG_DONE.txt"
popup "APPLE/GOOGLE NAV DIAG DONE: REMOVE USB"
exit 0
