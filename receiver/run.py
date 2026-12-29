# SPDX-License-Identifier: GPL-3.0-or-later
"""Run the EntryNav PC programs on private, connected Unix sockets."""
import argparse
import hashlib
import json
import os
import resource
from pathlib import Path
import socket
import subprocess as sp
import tempfile
from contextlib import contextmanager

BUILD = Path(__file__).resolve().parent / "build"


def check(ok, reason):
    if not ok:
        raise RuntimeError(reason)


def credentials(root, name):
    cert, key = root / (name + ".crt"), root / (name + ".key")
    sp.run(["openssl", "req", "-x509", "-newkey", "rsa:2048", "-nodes", "-sha256",
            "-days", "1", "-subj", "/CN=entrynav-lab.invalid",
            "-addext", "subjectAltName=DNS:entrynav-lab.invalid",
            "-keyout", key, "-out", cert], check=True, stderr=sp.PIPE, timeout=15)
    return cert, key


def fixture(root, frames):
    video = root / "fixture.h264"
    sp.run(["ffmpeg", "-v", "error", "-f", "lavfi", "-i", "testsrc2=size=800x480:rate=30",
            "-frames:v", str(frames), "-c:v", "libx264", "-profile:v", "baseline",
            "-pix_fmt", "yuv420p", "-x264-params", "aud=1", "-f", "h264", video],
           check=True, timeout=30)
    return video


def reference(video):
    return sp.check_output(["ffmpeg", "-v", "error", "-i", video, "-pix_fmt", "yuv420p",
                            "-c:v", "rawvideo", "-f", "hash", "-hash", "sha256", "-"],
                           timeout=15, text=True).strip().split("=")[1]


@contextmanager
def process(name, sock, args, capture, prefix=(), failure_test=False):
    fd = sock.fileno()
    proc = sp.Popen([*prefix, BUILD / name, str(fd), *args], pass_fds=(fd,),
                    stdout=sp.PIPE if capture else None, text=True,
                    stderr=sp.PIPE if failure_test else None)
    sock.close()
    try:
        yield proc
    finally:
        if proc.poll() is None:
            proc.kill()
        proc.wait()


def summary(output):
    return json.loads(next(line for line in reversed(output.splitlines()) if line.startswith("{")))


def session(pair, video, frames, expected=None, bad_trust=None, arm=()):
    mode = "test" if expected else "demo"
    args = [*pair, bad_trust or pair[0], mode]
    send = [*pair, video] + (["--expect-input"] if expected else [])
    a, b = socket.socketpair()
    receiver = "receiver-arm" if arm else "receiver"
    with a, b, process(receiver, a, args, True, arm, bool(bad_trust)) as rx, \
            process("peer", b, send, False, failure_test=bool(bad_trust)) as peer:
        output, error = rx.communicate(timeout=frames / 30 + (45 if arm else 12))
        if mode == "demo" and rx.returncode == 2:
            return
        peer.communicate(timeout=6)
        if bad_trust:
            # Pinned SDK error 24 is SSL_HANDSHAKE. A crash or unrelated
            # setup failure must not be mistaken for certificate rejection.
            check(rx.returncode == peer.returncode == 1 and '"frames"' not in output
                  and "AaSdk error code: 24," in error and "First frame" not in error,
                  f"Expected TLS rejection, got {error}")
            print("PASS  untrusted certificate rejected")
            return
        check(rx.returncode == peer.returncode == 0, f"Receiver {rx.returncode}, peer {peer.returncode}")
        result = summary(output)
        check(result["frames"] == frames, "Lost frames")
        check(result["focus_grants"] == result["focus_releases"] == 2, "Focus cycle incomplete")
        check(result["short_reads"] and result["short_writes"], "Expected fragmented transfers")
        if expected:
            check(result["sha256"] == expected, "Decoded pixels differ from reference")
            check(result["input_events"] == 3, "Incomplete input sequence")
        print("PASS ", json.dumps(result))


def disconnect(pair):
    a, b = socket.socketpair()
    with a, b, process("receiver", a, [*pair, pair[0], "test"], True, failure_test=True) as rx:
        b.settimeout(4)
        check(b.recv(4, socket.MSG_WAITALL) == bytes([0, 3, 0, 6]), "Unexpected version envelope")
        b.close()
        _, error = rx.communicate(timeout=5)
        check(rx.returncode == 1 and "AaSdk error code: 10," in error,
              f"Expected USB transfer error after peer loss, got {error}")
        print("PASS  interrupted handshake")


def arm_command(temp):
    root = Path(os.environ["ARM_DEPS"]).resolve()
    plugins = {
        "libgstapp.so": "523c9143392937487f618bc6cd0b5baaa684f205f7bbdce58946ea49e5ed2b45",
        "libgstffmpeg.so": "bf0cf754836b1386985ded770ca3d1122848a8475eb1c5a0dc0b829c4c746552",
    }
    for name, digest in plugins.items():
        check(hashlib.sha256((root / "plugins" / name).read_bytes()).hexdigest() == digest,
              f"Unexpected ARM plugin {name}")
    # Restrict the emulated loader and plugin paths to the public test stack.
    return [root / "qemu-arm", "-cpu", "cortex-a9,neon=off,vfp-d32=off",
            "-E", "LC_ALL=C", "-E", "LANG=C", "-L", root / "runtime", "-E", "LD_LIBRARY_PATH=/lib",
            "-E", "GST_PLUGIN_PATH=", "-E", "GST_PLUGIN_SYSTEM_PATH=",
            "-E", "GST_REGISTRY_FORK=no", "-E", f"GST_REGISTRY={temp}/gst.registry",
            "-E", f"LAB_APP={root}/plugins/libgstapp.so",
            "-E", f"LAB_FFMPEG={root}/plugins/libgstffmpeg.so"]


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("mode", choices=["demo", "test", "arm"])
    args = parser.parse_args()
    resource.setrlimit(resource.RLIMIT_CORE, (0, resource.getrlimit(resource.RLIMIT_CORE)[1]))
    os.umask(0o077)
    with tempfile.TemporaryDirectory(prefix="entrynav-") as temp:
        root = Path(temp)
        pair = credentials(root, "lab")
        if args.mode == "demo":
            session(pair, fixture(root, 600), 600)
            return
        video = fixture(root, 60)
        digest = reference(video)
        if args.mode == "arm":
            session(pair, video, 60, digest, arm=arm_command(root))
            return
        session(pair, video, 60, digest)
        print("Testing expected failures", flush=True)
        other, _ = credentials(root, "untrusted")
        session(pair, video, 60, digest, other)
        disconnect(pair)
        print("Starting a fresh session after disconnect", flush=True)
        session(pair, video, 60, digest)


if __name__ == "__main__":
    main()
