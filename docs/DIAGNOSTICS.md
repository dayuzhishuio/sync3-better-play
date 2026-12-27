# Diagnostics

The diagnostic package is read-only and does not install or modify runtime
files.

## Collection

1. Connect CarPlay and start Apple Maps or Google Maps navigation.
2. Wait for the first maneuver.
3. Insert the diagnostic USB stick.
4. Keep navigation running until the completion popup.
5. Remove the USB stick and share the generated directory.

## Contents

```text
REPORT.txt
trace-before.log
trace.log
apple-delta.log
navd.out
installed-version.txt
profile.txt
installed_mods.txt
installed-files.txt
iap2_device_static.cfg
tmp-iap2_device.cfg
startup_gf.sh
pps/guidance_*.txt
pps/guidance_maneuver_*.txt
process/pidin-ar*.txt
```

Treat the output as private because it can contain road names, destination
data and SYNC configuration.
