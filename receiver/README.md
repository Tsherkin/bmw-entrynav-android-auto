# Offline projection receiver

This Linux demo runs a receiver and a simulated phone as separate processes. The phone sends a generated 800×480 H.264 test pattern. The receiver decodes it, handles display focus and returns rotary and select events. The test compares the decoded pixels with a separate FFmpeg decode.

Run the commands below from `receiver/`. The demo never opens a physical USB device or listens on a network port. No vehicle files or saved credentials are needed.

## Quick checks

With GNU Make, a C++14 compiler, Python 3.11+, pkg-config and libusb 1.0 development files, run

```sh
make phone-tools-test baseline-test
```

This tests the USB selector, simulated adb forwarding and version replies, and ARM report validation. The tests use fake devices and reports. The [optional PC phone checks](PHONE.md) are separate, explicit commands.

## Build and test the desktop receiver

Use a C11/C++14 Linux toolchain with Git, tar, GNU patch, CMake, Make, pkg-config and Python. Install the OpenSSL and FFmpeg command-line tools. FFmpeg needs the testsrc2 filter and libx264 encoder. The build also needs these development packages.

| Dependency | Tested setup |
| --- | --- |
| [AASDK](https://github.com/f1xpl/aasdk/tree/046b3b381595509d0939fa84b14a90978f46ff63) | Pinned commit plus [the project patch](aasdk.patch) |
| [Boost](https://archives.boost.io/release/1.85.0/source/) | 1.85.0 with Asio headers, System, Log and dependencies |
| [Protobuf](https://github.com/protocolbuffers/protobuf/tree/v3.20.3) | 3.20.3, matching protoc, headers and shared runtime |
| Media | SDL2, libavcodec and libavutil |
| Transport | libusb 1.0 and OpenSSL with TLS 1.2 support |

Obtain a full clone of AASDK outside this repository once. If you have one already, point `AASDK_REPO` at it and skip cloning.

```sh
git clone --no-checkout https://github.com/f1xpl/aasdk.git ../../aasdk
export AASDK_REPO="$(cd ../../aasdk && pwd)"
make -j4 test
```

For Boost and Protobuf in a shared non-system prefix, export `DEPS` as its absolute path before running Make. Use the same environment for subsequent targets. The prefix should contain `bin/protoc`, `include/` and `lib/`. Keep its `bin/` on PATH. The SDK and receiver must use the same headers and libraries.

[prepare_sdk.py](prepare_sdk.py) reads commit `046b3b381595509d0939fa84b14a90978f46ff63` from the external clone, applies the patch to an ignored build copy and removes the SDK's default credential strings before compilation. It leaves the external checkout unchanged. Make generates the Protobuf bindings locally. Use a fresh `receiver/build/` directory after a dependency or patch change.

## What a passing run means

1. [run.py](run.py) creates a private Unix socket pair, temporary TLS credentials and a synthetic video stream. The receiver uses AASDK USBTransport over [simulated endpoints](simulated_accessory.hpp) that force partial transfers.
2. [peer.cpp](peer.cpp) tests an invalid display, acquires display 0, releases it halfway through, reacquires it and releases it on shutdown. It checks five focus replies, 60 acknowledgements and the scroll, select press and select release sequence.
3. [receiver.cpp](receiver.cpp) uses FFmpeg and the SDL dummy video driver for the test. The runner checks the pixel digest, focus counts and split transfers. It also checks rejection of an untrusted certificate, interrupted startup and a clean new session.

For a 20-second windowed demo, run `make demo` in a graphical session. Use the arrow keys or mouse wheel to rotate, Enter to select and Esc to exit. The terminal prints the events. The generated pattern does not respond to input.

The [optional ARM test](arm/README.md) runs the receiver under QEMU. The [session headers](session/) include support code for other lab experiments. This demo negotiates only video and input. Phone authentication, live projection, native audio, vehicle controls and deployment are still open.
