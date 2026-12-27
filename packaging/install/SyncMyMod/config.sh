#!/bin/sh
# shellcheck disable=SC2034

### FordBetterPlay Apple/Google installer settings ###

# UPDATE installs cleanly or replaces the current FordBetterPlay runtime.
ACTION="UPDATE"

# Uninstall package overrides this to 1.
PURGE=1

# Apple Maps / Google Maps CurrentList + maneuver cache only.
PROFILE="apple-google"

# Required FMods Tools generation.
MIN_MODTOOLS_VERSION="2.8"

### ADVANCED SETTINGS ###

# Startup hook is required.
BOOT_HOOK=""
