# Testing and recovery boundaries

## Current authorized scope

Repository development uses host-side synthetic tests and read-only analysis of existing local files. Preparing this publication did not connect to a car, scan a vehicle network, send diagnostics, modify coding, activate debug services or write firmware.

Public tests must run without a vehicle, phone, vendor firmware, credentials or administrator privileges. Build outputs belong in an ignored directory. Inputs must be synthetic or separately licensed for redistribution.

## Requirements before any future hardware work

Hardware testing is a separate task requiring explicit authorization and a documented bench plan. Before proposing it, establish:

- Exact hardware/software applicability and an independent record of the original state.
- A complete backup strategy that accounts for device-specific data and a demonstrated restoration method on appropriate bench hardware.
- A reliable power arrangement and recovery procedure that does not depend on the experimental receiver starting successfully.
- Resource ownership and restoration for display, audio, microphone, USB and controls, including failures, disconnects and timeouts.
- Preservation of vehicle warnings, calls and stock functionality; no testing while driving.

No recovery method for this target is supplied or claimed here. Do not infer safety from a successful emulated test, a spare programming archive, a checksum, or recovery instructions for a different BMW head-unit family.

## Test evidence requirements

Record the source revision, compiler/dependency versions, command, fixture provenance and observed result. Label tests as host, emulated, static comparison or hardware. Use negative controls for malformed input, overflow, lifecycle order and buffer ownership. Report what remains untested with the result.
