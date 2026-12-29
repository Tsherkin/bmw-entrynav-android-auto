# Contributing

Start with [the evidence ledger](docs/progress.md) and [roadmap](ROADMAP.md). Keep changes small and state the concrete question they answer.

For research, distinguish an observation, an upstream claim and a hypothesis. Identify software-family applicability, method, result and limitations. Use sanitized summaries and public links; do not attach firmware, coding exports or diagnostic captures to issues or pull requests.

For code, include source provenance and synthetic tests that run without vehicle access, secrets or proprietary dependencies. Use GPL-3.0-or-later for original contributions. Preserve all third-party notices and verify license compatibility before proposing copied or modified upstream code. Do not import NBT-AAD or TurboCode code under this project's GPL grant.

Before submitting:

1. Run `sh tests/run.sh` and `make -C receiver phone-tools-test baseline-test`. For receiver changes, follow the [receiver guide](receiver/README.md) and state which platforms you tested.
2. Inspect every staged file and its diff, including commit metadata and filenames.
3. Remove personal data, real VIN/vehicle order, ECU identifiers, addresses, local paths, private logs, credentials and generated artifacts.
4. Explain what passed and what remains unverified. Never describe synthetic results as vehicle or phone success.

Keep raw evidence in a separate private location, not merely an ignored folder within a public checkout. `.gitignore` cannot protect a file already tracked or deliberately force-added. Report accidental exposure privately to the maintainer; do not quote the secret in a public issue.

Vehicle connections, diagnostic transmissions, coding, firmware writes, access bypass and deployment are outside the current contribution workflow. See [testing and recovery](docs/testing-recovery.md).
