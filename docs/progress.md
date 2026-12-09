# Progress and evidence ledger

Publication baseline: 9 December 2026. Existing research reviewed from October–November 2026.

## Evidence levels

- **Owner-reported:** supplied observations and completed work.
- **Saved evidence:** local artifacts inspected during earlier work; high-level conclusions retained here, raw evidence withheld.
- **Comparison-image finding:** static or isolated analysis of a different software release; not established for the installed unit.
- **Synthetic test:** fabricated input, a simulated peer or public userspace emulation; not phone/vehicle interoperability.
- **Hypothesis:** design proposal awaiting evidence.

## Established progress

| Milestone | Evidence level | Result and boundary |
| --- | --- | --- |
| Homemade ENET cable built and connected | Owner-reported and saved diagnostic evidence | Complete; not a future prerequisite. |
| E-Sys ECU communication and FA/SVT/NCD inventory | Saved evidence | Complete; private configuration and raw exports withheld. |
| HU_ENTRYNAV family identified | Saved evidence | First generation; do not substitute NBT EVO or EntryNav2 assumptions. |
| Comparison firmware inspected | Comparison-image finding | ARM/Linux runtime and graphics/audio/USB candidates mapped; exact installed image remains a gap. |
| Receiver session experiments | Synthetic test | Local PC tests exercise encrypted control/media with a synthetic peer; not a real phone. |
| ARM media and graphics experiments | Synthetic test | Local QEMU/public-userspace reports cover decoding, queueing and software graphics; not stock GPU or vehicle execution. |
| Public self-contained source subset | Synthetic test | Existing owned media primitives extracted without private artifacts; see source README for reproducible checks. |
| Offline HSFZ summary | Synthetic test | New publication utility; not previously used to establish the E-Sys milestone. |

The preserved broader lab's latest ARM graphics report records 102 cases and six pixel readbacks. This is a historical report reviewed for publication, **not a fresh execution of that suite here**. Its fixtures, toolchains and private comparison dependencies are not all part of this public repository. Do not equate that count with public test coverage or hardware success.

## Open gates

No verified current-phone Android Auto session, stock EntryNav display/audio/input integration, supported SSH or application-launch path, exact installed-runtime match, complete recoverable backup, or native vehicle deployment is established by this repository.

## Private provenance retained

The owner's research pack, feasibility report, firmware inspection, development-status report, display/audio/USB/input studies and offline-lab sources were reviewed. Existing original directories and archives remain unchanged. Public documentation is newly written from high-level findings; private reports were not copied wholesale.

The result is a conservative publication baseline. Work omitted for dependency or license review is retained locally, not discarded or represented as nonexistent. [Provenance](provenance.md) records publication decisions; [roadmap](../ROADMAP.md) makes the next work explicit.
