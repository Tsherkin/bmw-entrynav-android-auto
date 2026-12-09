# Offline diagnostic tools

`hsfz_summary.py` is a new, independently written publication utility. It was not the tool used for the owner's earlier E-Sys work. It reads a saved local regular file and validates complete HSFZ frame boundaries, with a 1 MiB input limit and 64 KiB frame-body limit. These limits are local policy, not protocol maxima.

Requirements: Linux and Python 3, standard library only. Symlinks and non-regular files are rejected.

```sh
python3 -B tools/hsfz_summary.py /path/to/private/reassembled-stream
python3 -B -m unittest discover -s tests -p test_hsfz_summary.py -v
```

Input must contain concatenated, reassembled HSFZ frames: a four-byte big-endian body length, a two-byte control word, then that many body bytes. TCP reconstruction, PCAP, hexadecimal text and E-Sys log parsing are out of scope. An empty stream returns zero counts. Malformed/truncated input exits with status 2; no partial summary is returned.

Output contains only aggregate frame counts (`frames`, `diagnostic`, `acknowledgement`, `other`). It omits network/ECU addresses, identifiers and payloads. It does not interpret UDS services or certify that the original traffic was read-only. This is not a capture anonymizer: keep the original file private and review any output before sharing.

The tool has no networking, subprocesses, device access or file writes. Tests use fabricated byte strings. Protocol background: [Scapy HSFZ reference](https://scapy.readthedocs.io/en/latest/api/scapy.contrib.automotive.bmw.hsfz.html); no Scapy implementation is copied or required.
