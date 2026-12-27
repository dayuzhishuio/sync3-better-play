FordBetterPlay Apple/Google Diagnostic

Read-only collector. Use while CarPlay navigation is active.

Collects:
- fbp-navd trace before and after PPS sampling;
- process inventory;
- PPS guidance/guidance_maneuver at 1-second intervals;
- iAP2 source/effective configs;
- startup_gf.sh and the FBP block;
- runtime and lock metadata.

It does not install, patch, restart, stop, or send cluster frames.

20261205L avoids both `ls` on the live PPS directory and `ps -ef`, which can
block on QNX while guidance objects are active. `pidin ar` is retained.
It also collects the bounded `apple-delta.log`.
