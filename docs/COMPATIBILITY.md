# Compatibility

The build targets Ford SYNC 3.4 on QNX 6.5.

The runtime depends on:

- `/pps/services/multimedia/ipod-cp/guidance`
- `/pps/services/multimedia/ipod-cp/guidance_maneuver`
- `VS_CLUSTER_PROXY`
- `0x5002` navigation envelope
- `0x500B`, `0x500A`, `0x5009`, `0x500F` sub-messages
- `libNS_FrameworkUnified.so`

Compatibility can differ by APIM firmware, vehicle region and cluster type.
Record the SYNC version and run diagnostics before treating a new vehicle as
supported.
