# Publication provenance and exclusions

## Original artifacts

The owner has an existing research pack and a larger offline project with reports, synthetic receiver prototypes, firmware analysis, comparison libraries and third-party checkouts. This public repository is a new clean tree, not a history rewrite or a copy of that entire workspace. Original files and archives remain intact.

Original media primitives and their synthetic harnesses are selected into `src/` and `tests/`. See [the source inventory](../src/README.md) for file-level provenance and reproduction details. The HSFZ summary tool and repository documentation were written during publication preparation. No newly created code is presented as an already tested vehicle capability.

## Licensing

Original published documentation and user-owned code are GPL-3.0-or-later. Existing SPDX declarations are preserved; publication copies without declarations receive consistent notices. The canonical GPL text is included as `LICENSE`. Upstream authors retain the rights to their contributions. See [NOTICE](../NOTICE).

## Receiver source review

The December 14 development checkpoint supplied the two-process demo, its session support code and the standalone phone checks. The public build replaces local paths and saved comparison reports with external dependency settings and generated fixtures. Original project files without a previous identifier now carry the same GPL-3.0-or-later notice as the other project sources.

| Published files | Origin and changes |
| --- | --- |
| [Receiver](../receiver/), peer, display, simulated transport and H.264 decoder | Project C/C++ implementation. The runner generates the video, test certificate and key at runtime. Private regression fixture readers are excluded. |
| [Session headers](../receiver/session/) | Original lab code using external AASDK interfaces. The demo enables video, focus and input. Audio, microphone and navigation experiments remain outside its test coverage. |
| [ARM code](../receiver/arm/) | Project decoder, buffer handling, generic report checks and adapted cross-build script. The package checksum list covers public Ubuntu multimedia packages. No reports, firmware, sysroot or binaries are included. |
| [Phone tools](../receiver/PHONE.md) | Project USB selector, adb version check and fake-device tests. The optional live check uses an external adb installation. |
| [SDK patch](../receiver/aasdk.patch) | Project changes against [f1xpl/aasdk](https://github.com/f1xpl/aasdk/tree/046b3b381595509d0939fa84b14a90978f46ff63). Affected upstream files carry GPL-3.0-or-later notices. The patch keeps upstream attribution and applies only to the pinned build copy. |

The SDK checkout, generated protocol bindings, Boost, Protobuf, OpenSSL, SDL, libusb, FFmpeg and the legacy ARM stack remain external. The repository distributes source and tests only.

## Excluded from the public tree and history

- VIN, vehicle order, identifying ECU details, configuration exports and complete fitted-equipment lists.
- FA, NCD, SVT and CAFD files; private diagnostic logs, packet captures and raw responses.
- Private network addresses, local machine/user paths, location information and personal account data. The phone tool uses loopback for a local adb forward.
- SSH/private keys, tokens, credentials, certificates and generated TLS fixture secrets.
- E-Sys/PSdZData software, firmware payloads, vendor libraries, extracted filesystems and proprietary documents.
- Third-party source checkouts, installers, patches with unresolved provenance, and copyrighted media assets.
- Local Git histories, build trees, archives, caches and generated reports containing private evidence.

The public GitHub owner name and external authors' public attribution names are necessarily visible in links/credits. No local username or personal contact address is required by the source tree. Commit metadata uses the verified GitHub account's no-reply address.

## Review process

Publication uses an explicit file inventory, text/secret/identifier scans, source review, synthetic tests and inspection of the complete staged diff. It starts with a new Git history so excluded material is not left in earlier commits. `.gitignore` is a defense against accidental additions, not an anonymizer or a complete safety guarantee. Future changes require the same review.
