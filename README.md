# BMW EntryNav Android Auto

Independent research toward a **software-only native Android Auto receiver on first-generation BMW HU_ENTRYNAV**, using an F36 as the research target. The intended receiver would run alongside the original Linux/GENIVI software and use the existing display, audio and iDrive controls, without an aftermarket MMI.

**Research prototype — not a working retrofit. No installer, verified phone interoperability, SSH-enabling method or vehicle deployment is provided.**

This is the owner's research project. It is not a repackaging of TurboCode or NBT-AAD, and it does not target NBT, NBT EVO or HU_ENTRYNAV2. Those systems are useful references but have different platform requirements.

## Current status

The homemade ENET cable has already been built and connected. E-Sys ECU communication, FA/SVT/NCD inventory and substantial offline research are complete. Rebuilding the cable or repeating vehicle identification is not the next milestone.

| Finding | Evidence and limit |
| --- | --- |
| First-generation HU_ENTRYNAV identified | Existing private inventory and owner observations; vehicle-specific exports are withheld. |
| ENET/HSFZ diagnostic communication established | Saved E-Sys records; this does not establish a shell, firmware readback or permission to launch applications. |
| Linux/GENIVI family | [BMW's platform description](https://www.press.bmwgroup.com/global/article/detail/T0194311EN/bmw-group-recognises-suppliers-for-best-innovations?language=en), supported by offline comparison-image analysis. |
| ARM Linux, graphics, decoder, audio and USB interfaces investigated | Static evidence from comparison firmware; not an exact dump of the installed unit. |
| Encrypted receiver and media experiments exist locally | Synthetic peer tests on PC and public ARM userspace in QEMU; not a current Android phone or stock BMW runtime. |
| Public source baseline | Selected existing, self-contained media primitives and synthetic tests, plus an offline diagnostic summary tool. The broader lab remains unpublished pending dependency and provenance review. |
| Native Android Auto on EntryNav | **Unproven.** Execution, recovery, phone negotiation and native integration remain open. |

Read the [evidence ledger](docs/progress.md) for what was actually observed, the [architecture research](docs/architecture.md) for hypotheses, and the [roadmap](ROADMAP.md) for next steps.

## Repository map

- [`src/`](src/README.md): genuine existing project code selected from the offline lab; no vendor binaries or borrowed receiver implementation.
- [`tests/`](tests/): synthetic host tests, without vehicle access or firmware dependencies.
- [`tools/`](tools/README.md): bounded, read-only analysis of a local HSFZ byte stream. No sockets, ECU discovery or diagnostic transmission.
- [`docs/`](docs/): architecture, diagnostics, progress, firmware/recovery boundaries, provenance and research references.
- [`CONTRIBUTING.md`](CONTRIBUTING.md): evidence standards, reproducibility and publication rules.

## Run the offline checks

On Linux, install a C11 compiler with sanitizers, Python 3, pkg-config, FFmpeg and its `libavutil`/`libswresample` development files. Then run:

```sh
sh tests/run.sh
```

The tests use generated data and write only to ignored `build/` directories or temporary synthetic-test files. No vehicle, phone, firmware or credentials are required. See [source test details](src/README.md) and [diagnostic tool usage](tools/README.md).

## Scope

The work concerns receiver protocol behavior, target ABI compatibility, media buffering, display composition, audio focus, microphone access and iDrive input. Proposed implementation boundaries are described in [architecture.md](docs/architecture.md).

There is no vehicle coding, flashing, access bypass, debug-service activation, firmware redistribution or production support in this repository. A Linux executable, a successful cross-link or a QEMU test does not demonstrate a safe deployment route. See [testing and recovery](docs/testing-recovery.md).

## License and credits

User-owned code and original documentation are released under **GPL-3.0-or-later**, consistent with the existing lab's marked source. See [LICENSE](LICENSE), [NOTICE](NOTICE) and [provenance](docs/provenance.md). External references keep their own licenses; none are relicensed by this repository.

We credit [Sq00ky/NBT-AAD](https://github.com/Sq00ky/Supra-iDrive6-Android-Auto), [TurboCode](https://turbocode.shop/nbt-evo-android-auto/), and [Michal Szwaj's OpenAuto](https://github.com/f1xpl/openauto) for related work. Their software is not bundled here. [Research links and applicability](docs/references.md) explain the platform and license boundaries.

Independent project; not affiliated with or endorsed by BMW, Marelli, Google, TurboCode or the referenced projects. Product names belong to their respective owners.
