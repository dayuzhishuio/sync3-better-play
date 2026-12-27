#!/bin/sh
# Common SyncMyMod / FMods installer contract.

log() {
    echo "${1}" >> "${LOG_FILE}"
}

output() {
    echo "${1}" > "${STATUS_FILE}"
    log "${1}"
    if [ "${FMODS_TEST_FAST:-0}" != "1" ]; then
        sleep "${2:-0}"
    fi
}

progress() {
    echo "PROGRESS ${1}" > "${STATUS_FILE}"
}

displayMessage() {
    echo "${1}" >> "${POPUP}"
    utserviceutility popup "${POPUP}"
    exit 0
}

requireModTools() {
    tools="$1"
    minimum="$2"
    if ! grep -q "${tools}" "${DEV_DIR}/mods_tools.txt" 2>/dev/null; then
        displayMessage "FMods Tools not found. Installation aborted."
    fi
    have=$(grep "${tools}" "${DEV_DIR}/mods_tools.txt" |
           awk -F'_' '{ print $NF }')
    if ! awk 'BEGIN { exit !('"${have}"' >= '"${minimum}"') }'; then
        displayMessage "FMods Tools ${minimum} or higher not found. Installation aborted."
    fi
}

startScreen() {
    chmod a+x "${DEV_DIR}"/* 2>/dev/null
    instutility &
    if [ "${FMODS_TEST_FAST:-0}" != "1" ]; then
        sleep 2
    fi
}

installationTerminated() {
    while [ -e "${USB_PRESENT:-${USB_ROOT}}" ]; do
        sleep 1
    done
    output "REBOOT" 3
    exit 0
}

finish() {
    progress 100
    output "${1}" 2
    output "Please remove the USB stick to reboot."
    remount_ro.sh
    sync
    sync
    sync
    installationTerminated
}

sha1Hash() {
    hash=$(openssl dgst -sha1 "$1" 2>/dev/null)
    printf "%s" "${hash#*= }"
}

getStoredHash() {
    awk -v name="$2" '$2 == name { print $1; exit }' "$1"
}

isRegistered() {
    grep -qx "$1" "${MODS_LIST}" 2>/dev/null
}

registerMod() {
    isRegistered "$1" || echo "$1" >> "${MODS_LIST}"
}

unregisterMod() {
    if isRegistered "$1"; then
        sed -i -e "/^${1}$/d" "${MODS_LIST}"
    fi
}
