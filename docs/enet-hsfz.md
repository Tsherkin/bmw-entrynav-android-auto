# ENET and HSFZ diagnostics

## Completed work

The owner's homemade ENET cable is already built and was used successfully with E-Sys. Existing private logs and inventory identify HU_ENTRYNAV and record HSFZ diagnostic communication over TCP port 6801. FA/SVT/NCD inventory and offline consistency checks have already been performed. No new vehicle connection was made to prepare this repository.

The local research distinguishes head-unit data-identifier reads from separate gateway jobs. A gateway upload operation is not evidence that the head unit exposes firmware readback. An operation labeled as a read by a diagnostic application can include session changes or routines; a captured job must not be replayed blindly.

## What that establishes

- ENET provides a network path used for diagnostics.
- HSFZ frames carry control information and addressed diagnostic traffic.
- UDS services and the addressed ECU determine the operation's behavior.
- A diagnostic connection does not establish SSH, root access, a filesystem dump, application execution or Android Auto capability.

The gateway endpoint and a head-unit shell endpoint must not be assumed to be the same. No vehicle addresses, tester traces, raw responses, DIDs from private configuration, VINs or inventory exports are included here.

## Public tool

[`hsfz_summary.py`](../tools/hsfz_summary.py) inspects an already reassembled, local HSFZ stream. It validates framing and reports only aggregate counts for diagnostic, acknowledgement and other control frames. It does not display addresses, payload bytes, identifiers, per-frame lengths or service values. It cannot ingest E-Sys logs or PCAP directly and does not reconstruct TCP streams.

The tool opens no socket and cannot send a diagnostic request. Its output is a structural check, not a guarantee that a capture is anonymized or that its original operations were read-only. Keep raw inputs outside the repository. The test data is synthetic.

The protocol reference is [Scapy's HSFZ documentation](https://scapy.readthedocs.io/en/latest/api/scapy.contrib.automotive.bmw.hsfz.html). Scapy also supplies active socket and scanning APIs; those are not used by this repository. The summary tool is an independently written, minimal parser, not copied Scapy source.
