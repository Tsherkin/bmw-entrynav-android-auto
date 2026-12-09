# Firmware research

## What has been learned

Offline comparison-image analysis identified ARM Linux applications, legacy runtime dependencies, X11/GENIVI display components, EGL/GLES, NVIDIA H.264 decoding candidates, ALSA/JACK routing and USB accessory support. See [architecture](architecture.md) for the claim boundaries.

The research also inspected startup, permissions, integrity behavior, decoder lifecycle and USB/input integration. Those findings are engineering leads; they do not establish an authorized or recoverable execution route.

## What is deliberately absent

This repository contains no BMW firmware, E-Sys/PSdZData packages, vendor libraries or headers, extracted filesystems, boot images, proprietary diagnostic descriptions, coding exports, disassembly dumps, screenshots of private data, keys or provisioning material. It contains no download mirror or instructions to obtain unauthorized copies.

A programming package is not a complete backup of an individual unit. It may omit device-specific provisioning, persistent data and keys. Hashes can detect a changed local file but cannot establish vendor authenticity or recoverability.

## Offline research method

1. Keep lawfully obtained artifacts outside all public Git trees, with private inventories and checksums.
2. Record software family, component role and version applicability privately before drawing architecture conclusions.
3. Prefer static parsing of ELF metadata, imports, configuration and interfaces. Do not execute extracted startup scripts or vendor binaries as part of repository tests.
4. Reproduce isolated algorithm behavior with original synthetic fixtures and public dependencies.
5. Publish concise conclusions with evidence level and limitations, not proprietary byte ranges or car-specific exports.

A comparison release, cross-link success and an emulated public runtime are separate kinds of evidence. None substitutes for matching installed software, real hardware behavior, supported execution or a recovery plan. [Testing and recovery](testing-recovery.md) defines those gates.
