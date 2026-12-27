# FordBetterPlay Apple/Google maps

Standalone Ford SYNC 3 CarPlay navigation bridge for Apple Maps and Google
Maps.

## Supported maps

- Apple Maps
- Google Maps

The Amap/Baidu Generic routing path is not included.

## How it works

```text
PPS guidance + guidance_maneuver delta
  -> maneuver cache
  -> CurrentList selection
  -> navigation core
  -> Ford cluster output
  -> VS_CLUSTER_PROXY / 0x5002
```

The output uses the Ford cluster envelope and navigation sub-messages already
used by SYNC 3.4:

```text
0x500B active
0x500A road
0x5009 distance + maneuver
0x500F remaining time + distance
```

## Status

Release candidate. The dedicated Apple/Google build has passed offline
protocol, output, cache and installer tests. Vehicle validation should be
completed before publishing a stable release.

## Requirements

- SYNC 3.4 on QNX 6.5;
- FMods jailbreak with FMods Tools 2.8 or newer;
- wired CarPlay;
- a cluster configured to accept navigation data.

Vehicle and APIM compatibility must be checked against
[docs/COMPATIBILITY.md](docs/COMPATIBILITY.md).

## Installation

Extract the release ZIP to an empty USB root. The root must directly contain:

```text
DONTINDX.MSA
SyncMyMod/
```

Install with the engine off, then remove the USB stick after the installer
finishes and allow SYNC 3 to reboot.

This package uses the same installation location as FordBetterPlay. Only one
version can run at a time.

## Reporting issues

If navigation guidance does not appear on the instrument cluster, or behaves
incorrectly, collect a diagnostic bundle before reporting the problem:

1. Extract `FordBetterPlay-AppleGoogle-Diag-1.0.0-20261214A.zip` to the root of
   an empty USB stick, so that `DONTINDX.MSA` and `SyncMyMod/` sit directly at
   the root.
2. Connect wired CarPlay and start navigation in Apple Maps or Google Maps.
3. Wait for the first maneuver, then insert the diagnostic USB stick.
4. Keep navigation running until the completion popup appears.
5. Remove the USB stick and attach the generated diagnostic directory to your
   issue report.

The diagnostic package is **read-only**: it does not install, patch, restart,
stop, or send cluster frames. It collects `REPORT.txt`, `trace-before.log`,
`trace.log`, `apple-delta.log`, `navd.out`, version and profile metadata,
iAP2 configs, `startup_gf.sh`, and PPS guidance / maneuver samples.

When filing an issue, include:

- Vehicle model, model year, and SYNC 3.4 build
- FMods Tools version
- Steps to reproduce, expected behavior, and actual behavior
- The generated diagnostic directory

**Privacy note:**&#8203; the diagnostic output may contain road names, destination
data, and SYNC configuration. Review or redact sensitive details before
sharing it publicly.


## Uninstall

Use the corresponding uninstall ZIP, remove the USB stick after completion,
and reboot SYNC 3.

## Diagnostics

The diagnostic package is read-only. Insert it while navigation is active,
wait for the completion popup, then remove the USB stick and share the
generated directory.

## Build

Requirements:

- PowerShell 7;
- ARM GNU Toolchain with `arm-none-eabi-gcc`;
- `arm-none-eabi-readelf`.

```powershell
.\build\build_runtime.ps1
.\build\build_packages.ps1
.\tests\run_tests.ps1
```

Build outputs are written to `dist/`.

## Repository layout

```text
src/          Self-contained runtime source
packaging/    FMods install, uninstall and diagnostic templates
build/        Reproducible build scripts
tests/        Host-side Apple maneuver cache tests
docs/         Installation, diagnostics and compatibility notes
dist/         Generated release artifacts (ignored by Git)
```

## Disclaimer

This is an independent project. It is not affiliated with or endorsed by
Ford, Apple or Google. Installing a SYNC 3 mod is at the user's own risk.
