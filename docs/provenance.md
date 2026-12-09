# Publication provenance and exclusions

## Original artifacts

The owner has an existing research pack and a larger offline project with reports, synthetic receiver prototypes, firmware analysis, comparison libraries and third-party checkouts. This public repository is a new clean tree, not a history rewrite or a copy of that entire workspace. Original files and archives remain intact.

Original media primitives and their synthetic harnesses are selected into `src/` and `tests/`. See [the source inventory](../src/README.md) for file-level provenance and reproduction details. The HSFZ summary tool and repository documentation were written during publication preparation. No newly created code is presented as an already tested vehicle capability.

## Licensing

Original published documentation and user-owned code are GPL-3.0-or-later. Existing SPDX declarations are preserved; publication copies without declarations receive consistent notices. The canonical GPL text is included as `LICENSE`. Third-party material is not covered by this grant and is referenced rather than bundled.

The broad local receiver uses external SDKs and local patches. It is preserved unpublished until a file-level provenance and dependency review can separate owned code, licensed modifications, protocol definitions and private fixtures. This is not a claim that the existing research consists only of the small public subset.

## Excluded from the public tree and history

- VIN, vehicle order, identifying ECU details, configuration exports and complete fitted-equipment lists.
- FA, NCD, SVT and CAFD files; private diagnostic logs, packet captures and raw responses.
- Network addresses, local machine/user paths, location information and personal account data.
- SSH/private keys, tokens, credentials, certificates and generated TLS fixture secrets.
- E-Sys/PSdZData software, firmware payloads, vendor libraries, extracted filesystems and proprietary documents.
- Third-party source checkouts, installers, patches with unresolved provenance, and copyrighted media assets.
- Local Git histories, build trees, archives, caches and generated reports containing private evidence.

The public GitHub owner name and external authors' public attribution names are necessarily visible in links/credits. No local username or personal contact address is required by the source tree. Commit metadata uses the verified GitHub account's no-reply address.

## Review process

Publication uses an explicit file inventory, text/secret/identifier scans, source review, synthetic tests and inspection of the complete staged diff. It starts with a new Git history so excluded material is not left in earlier commits. `.gitignore` is a defense against accidental additions, not an anonymizer or a complete safety guarantee. Future changes require the same review.
