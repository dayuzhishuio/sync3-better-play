#!/bin/sh
# shellcheck disable=SC1091

MODNAME="FORDBETTERPLAY"
FANCYNAME="FordBetterPlay Apple/Google"
VERSION="1.0.0-ag"
AUTHOR="Jackie"
MODTOOLS="FMODS_TOOLS"

SCRIPT_HOME="$(cd "$(dirname "$0")" && pwd)"
FILES_DIR="${SCRIPT_HOME}/files"
SHELL_DIR="${FILES_DIR}/shell"

USB_ROOT=${USB_ROOT:-/fs/usb0}
DEV_DIR=${DEV_DIR:-/fs/rwdata/dev}
FBP_ROOT=${FBP_ROOT:-/fs/rwdata/fbp}
MODS_LIST=${MODS_LIST:-/fs/mp/etc/installed_mods.txt}
STARTUP_SCRIPT=${STARTUP_SCRIPT:-/fs/mp/scripts/startup_gf.sh}
IAP2=${IAP2:-/fs/mp/etc/mm/iap2_device_static.cfg}
STATUS_FILE=${STATUS_FILE:-/fs/tmpfs/status}
POPUP=${POPUP:-/tmp/popup.txt}
LOG_FILE=${LOG_FILE:-${USB_ROOT}/fordbetterplay-install.log}

FBP_BIN="${FBP_ROOT}/bin"
FBP_LIB="${FBP_ROOT}/lib"
FBP_BACKUP="${FBP_ROOT}/backup"
FBP_STATE="${FBP_ROOT}/state"
ROLLBACK_DIR="${FBP_ROOT}/.install-backup"

ENTRY_TEMPLATE="${FILES_DIR}/patch/startup_gf.entrypoint.sh"
ENTRY_BEGIN="# ----- BEGIN FORDBETTERPLAY ENTRYPOINT -----"
ENTRY_END="# ----- END FORDBETTERPLAY ENTRYPOINT -----"
LEGACY_BEGIN="# ----- BEGIN FBP NAVD -----"
LEGACY_END="# ----- END FBP NAVD -----"
LAUNCH_ANCHOR='^on .*/apps/SS_LaunchProcesses '
IAP2_BEGIN="# ----- BEGIN FORDBETTERPLAY IAP2 -----"
IAP2_END="# ----- END FORDBETTERPLAY IAP2 -----"

ROLLBACK_ARMED=0
ROOT_EXISTED=0

. "${SHELL_DIR}/fmods_shared.sh"
. "${SCRIPT_HOME}/config.sh"

PATH="${DEV_DIR}:$PATH"

requireModTools "${MODTOOLS}" "${MIN_MODTOOLS_VERSION}"
startScreen

echo "" > "${LOG_FILE}"
output "DEV ${FANCYNAME} V${VERSION} - by ${AUTHOR}" 2
log "mode=${ACTION} purge=${PURGE} boot_hook=${BOOT_HOOK} usb=${USB_ROOT}"

if [ ! -f "${DEV_DIR}/remount_rw.sh" ] ||
   [ ! -f "${DEV_DIR}/remount_ro.sh" ]; then
    displayMessage "FMods remount tools missing. Installation aborted."
fi
if [ ! -f "${STARTUP_SCRIPT}" ] || [ ! -f "${IAP2}" ]; then
    displayMessage "SYNC 3 target files missing. Installation aborted."
fi

remount_rw.sh
sleep 1
progress 10

case "${ACTION}" in
    INSTALL|UPDATE|UNINSTALL) ;;
    *) displayMessage "Invalid installer ACTION=${ACTION}" ;;
esac

stopMod() {
    pids=$(pidin ar 2>/dev/null |
           awk '/fbp-navd/ && !/awk/ { print $1 }')
    for pid in ${pids}; do
        kill -9 "${pid}" 2>/dev/null
    done
    try=0
    while [ "${try}" -lt 5 ]; do
        alive=0
        for pid in ${pids}; do
            if kill -0 "${pid}" 2>/dev/null; then
                alive=1
            fi
        done
        [ "${alive}" -eq 0 ] && break
        sleep 1
        try=$((try + 1))
    done
    rm -f "${FBP_ROOT}/navd.lock" 2>/dev/null
}

stripStartup() {
    awk \
        -v b="${ENTRY_BEGIN}" -v e="${ENTRY_END}" \
        -v lb="${LEGACY_BEGIN}" -v le="${LEGACY_END}" '
        $0 == b || $0 == lb { skip = 1; next }
        $0 == e || $0 == le { skip = 0; next }
        !skip { print }
    ' "${STARTUP_SCRIPT}"
}

replaceStartup() {
    cat "$1" > "${STARTUP_SCRIPT}"
    rm -f "$1"
    sync
    sync
    sync
}

patchStartup() {
    base="${FBP_STATE}/startup_gf.base"
    block="${FBP_STATE}/entrypoint.sh"
    next="${FBP_STATE}/startup_gf.new"
    mkdir -p "${FBP_STATE}"
    stripStartup > "${base}" || return 1
    anchors=$(grep -c "${LAUNCH_ANCHOR}" "${base}" 2>/dev/null)
    if [ "${anchors}" != "1" ]; then
        log "expected one SS_LaunchProcesses anchor, found ${anchors}"
        return 1
    fi
    cp "${ENTRY_TEMPLATE}" "${block}"
    awk -v blockfile="${block}" -v anchor="${LAUNCH_ANCHOR}" '
        NR == FNR { block = block $0 "\n"; next }
        $0 ~ anchor && !inserted {
            printf "%s", block
            inserted = 1
        }
        { print }
        END { if (!inserted) exit 1 }
    ' "${block}" "${base}" > "${next}" || return 1
    sh -n "${next}" 2>/dev/null || {
        log "startup syntax check failed"
        return 1
    }
    grep -qxF "${ENTRY_BEGIN}" "${next}" || return 1
    replaceStartup "${next}"
}

unpatchStartup() {
    next="${FBP_STATE}/startup_gf.unpatch"
    mkdir -p "${FBP_STATE}"
    stripStartup > "${next}" || return 1
    sh -n "${next}" 2>/dev/null || {
        log "unpatched startup syntax check failed"
        return 1
    }
    replaceStartup "${next}"
    ! grep -qxF "${ENTRY_BEGIN}" "${STARTUP_SCRIPT}"
}

iap2ExistingValid() {
    awk '
        /^[[:space:]]*\[guidance\]/ { g = 1; d = 0; next }
        /^[[:space:]]*\[gdisplay\]/ { d = 1; g = 0; next }
        /^[[:space:]]*\[/ { g = 0; d = 0; next }
        g && /^[[:space:]]*enable[[:space:]]*=[[:space:]]*(yes|on)[[:space:]]*$/ { e = 1 }
        g && /^[[:space:]]*component[[:space:]]*=/ { c = 1 }
        d && /^[[:space:]]*component[[:space:]]*=/ { dc = 1 }
        END { if (e && c && dc) print "1" }
    ' "${IAP2}" 2>/dev/null
}

stripIap2() {
    awk -v b="${IAP2_BEGIN}" -v e="${IAP2_END}" '
        $0 == b { skip = 1; next }
        $0 == e { skip = 0; next }
        !skip { print }
    ' "${IAP2}"
}

patchIap2() {
    if [ "$(iap2ExistingValid)" = "1" ]; then
        log "compatible iAP2 guidance/gdisplay sections preserved"
        return 0
    fi
    if grep -q '^[[:space:]]*\[guidance\]' "${IAP2}" ||
       grep -q '^[[:space:]]*\[gdisplay\]' "${IAP2}"; then
        log "incomplete iAP2 guidance configuration"
        return 1
    fi
    tmp="${IAP2}.fbp.$$"
    stripIap2 > "${tmp}" || return 1
    printf '\n' >> "${tmp}"
    cat >> "${tmp}" <<'EOF'
# ----- BEGIN FORDBETTERPLAY IAP2 -----
[guidance]
enable=yes
component=1

[gdisplay]
component=name::Cluster,maxcrn::32,maxdn::32,maxamrn::32,maxmd::64,maxgmc::4
# ----- END FORDBETTERPLAY IAP2 -----
EOF
    grep -q '^\[guidance\]' "${tmp}" &&
    grep -q '^\[gdisplay\]' "${tmp}" &&
    mv "${tmp}" "${IAP2}"
}

verifyPayload() {
    while read -r hash path; do
        [ -n "${hash}" ] || continue
        [ -f "${FILES_DIR}/${path}" ] || return 1
        [ "$(sha1Hash "${FILES_DIR}/${path}")" = "${hash}" ] || return 1
    done < "${FILES_DIR}/hashes.txt"
}

installPayload() {
    rm -rf "${FBP_ROOT}/bin.rollback" "${FBP_ROOT}/lib.rollback"
    [ -d "${FBP_BIN}" ] && mv "${FBP_BIN}" "${FBP_ROOT}/bin.rollback"
    [ -d "${FBP_LIB}" ] && mv "${FBP_LIB}" "${FBP_ROOT}/lib.rollback"
    mkdir -p "${FBP_BIN}" "${FBP_LIB}" "${FBP_BACKUP}" "${FBP_STATE}"
    cp "${FILES_DIR}/fbp/bin/fbp-navd" "${FBP_BIN}/fbp-navd"
    cp "${FILES_DIR}/fbp/lib/libFordBetterPlayHost.so" \
       "${FBP_LIB}/libFordBetterPlayHost.so"
    chmod 755 "${FBP_BIN}/fbp-navd"
    [ "$(sha1Hash "${FBP_BIN}/fbp-navd")" = \
      "$(getStoredHash "${FILES_DIR}/hashes.txt" "fbp/bin/fbp-navd")" ] ||
        return 1
    [ "$(sha1Hash "${FBP_LIB}/libFordBetterPlayHost.so")" = \
      "$(getStoredHash "${FILES_DIR}/hashes.txt" "fbp/lib/libFordBetterPlayHost.so")" ] ||
        return 1
    return 0
}

rollbackInstall() {
    stopMod
    if [ -f "${ROLLBACK_DIR}/iap2_device_static.cfg" ]; then
        cp "${ROLLBACK_DIR}/iap2_device_static.cfg" "${IAP2}" 2>/dev/null
    fi
    if [ -f "${ROLLBACK_DIR}/startup_gf.sh" ]; then
        cp "${ROLLBACK_DIR}/startup_gf.sh" "${STARTUP_SCRIPT}" 2>/dev/null
        chmod 755 "${STARTUP_SCRIPT}" 2>/dev/null
    fi
    rm -rf "${FBP_BIN}" "${FBP_LIB}"
    [ -d "${FBP_ROOT}/bin.rollback" ] &&
        mv "${FBP_ROOT}/bin.rollback" "${FBP_BIN}"
    [ -d "${FBP_ROOT}/lib.rollback" ] &&
        mv "${FBP_ROOT}/lib.rollback" "${FBP_LIB}"
    if [ "${ROOT_EXISTED}" -eq 0 ]; then
        rm -rf "${FBP_ROOT}"
    else
        rm -rf "${ROLLBACK_DIR}" 2>/dev/null
    fi
    sync
}

abortInstall() {
    if [ "${ROLLBACK_ARMED}" -eq 1 ]; then
        rollbackInstall
        log "rollback=restored previous runtime/startup/iAP2"
    fi
    output "FordBetterPlay V${VERSION}: ABORT - ${1}"
    log "result=ABORT rc=${2:-1}"
    remount_ro.sh
    sync
    exit "${2:-1}"
}

##########
# UNINSTALL
##########

if [ "${ACTION}" = "UNINSTALL" ]; then
    progress 30
    unpatchStartup || displayMessage "Could not remove the startup hook."
    stopMod
    unregisterMod "${MODNAME}"
    if [ -f "${FBP_BACKUP}/iap2_device_static.cfg.orig" ]; then
        cp "${FBP_BACKUP}/iap2_device_static.cfg.orig" "${IAP2}"
    else
        tmp="${IAP2}.fbp-uninstall.$$"
        stripIap2 > "${tmp}" && mv "${tmp}" "${IAP2}"
    fi
    if [ "${PURGE}" -eq 1 ]; then
        rm -rf "${FBP_ROOT}"
    else
        rm -rf "${FBP_BIN}" "${FBP_LIB}" "${FBP_STATE}"
    fi
    sync
    finish "FordBetterPlay V${VERSION} uninstalled."
fi

##########
# INSTALL / UPDATE
##########

if [ -d "${FBP_ROOT}" ]; then
    ROOT_EXISTED=1
fi
if [ "${ACTION}" = "INSTALL" ] && [ -f "${FBP_STATE}/version" ]; then
    finish "FordBetterPlay V$(cat "${FBP_STATE}/version") is already installed."
fi

progress 20
verifyPayload || displayMessage "USB payload is damaged."
output "USB payload verified." 1

if [ -d /fs/rwdata/desync ] || [ -e /fs/mp/bin/desync ]; then
    displayMessage "Uninstall B/Desync before installing FordBetterPlay."
fi

progress 35
stopMod
mkdir -p "${FBP_ROOT}" "${FBP_BACKUP}" "${FBP_STATE}" "${ROLLBACK_DIR}"
[ -f "${FBP_BACKUP}/iap2_device_static.cfg.orig" ] ||
    cp "${IAP2}" "${FBP_BACKUP}/iap2_device_static.cfg.orig"
cp "${IAP2}" "${ROLLBACK_DIR}/iap2_device_static.cfg"
cp "${STARTUP_SCRIPT}" "${ROLLBACK_DIR}/startup_gf.sh"
ROLLBACK_ARMED=1

progress 50
installPayload || abortInstall "installed payload verification failed" 31
patchIap2 || abortInstall "iAP2 configuration failed" 32
patchStartup || abortInstall "startup hook failed" 33

echo "${VERSION}" > "${FBP_STATE}/version"
cp "${FILES_DIR}/hashes.txt" "${FBP_STATE}/installed-files.txt"
printf '%s\n' "${PROFILE}" > "${FBP_ROOT}/profile"
printf '%s\n' "${VERSION}" > "${FBP_ROOT}/installed-version"

progress 75
rm -f "${FBP_ROOT}/navd.lock"
LD_LIBRARY_PATH="${FBP_LIB}:/fs/mp/usr/lib:/fs/mp/apps/usr/lib:/fs/mp/lib:/fs/mp/lib/dll:/apps/lib:/apps/usr/lib:/usr/lib:/lib:${LD_LIBRARY_PATH}" \
    "${FBP_BIN}/fbp-navd" >> "${FBP_ROOT}/navd.out" 2>&1 &
navd_pid=$!
sleep 2
if ! kill -0 "${navd_pid}" 2>/dev/null; then
    tail -n 20 "${FBP_ROOT}/navd.out" >> "${LOG_FILE}" 2>/dev/null
    abortInstall "fbp-navd failed to start" 34
fi
output "fbp-navd started pid=${navd_pid}." 1

progress 90
registerMod "${MODNAME}"
output "Registered ${MODNAME} in installed_mods.txt." 1

rm -rf "${FBP_ROOT}/bin.rollback" "${FBP_ROOT}/lib.rollback" "${ROLLBACK_DIR}"
ROLLBACK_ARMED=0
sync

finish "FordBetterPlay V${VERSION} installed. Profile=${PROFILE}."
