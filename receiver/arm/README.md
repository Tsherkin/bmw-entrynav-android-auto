# ARM receiver under QEMU

This optional test replaces the desktop video output with a headless ARMv7 hard-float GStreamer 0.10 software decoder. The simulated phone still runs on the PC. The peer sends the same generated video and checks the same three input events and five focus replies. The ARM input events are synthetic. No BMW libraries, drivers or firmware participate.

## Test the report validator separately

From `receiver/`, run `make baseline-test`. Four synthetic tests cover ARM attributes, symbol providers, versions and import counts. [check_baseline.py](check_baseline.py) contains the reusable part of the static report checker. The private comparison inventory and reports are excluded. This test makes no claim about the libraries installed in a vehicle.

## Cross-build and run

First complete the [desktop build](../README.md). The ARM build reuses the prepared SDK source and generated Protobuf code. It requires the Python `ziglang` package (tested with 0.17.0), a host `qemu-arm` executable (tested with 11.1.3) and an external directory of public dependencies. The build does not download or install packages.

Set `ARM_DEPS` to an absolute directory with the layout below. Symbolic links to existing public builds work. Use matching ARM hard-float libraries and headers throughout.

| Path under ARM_DEPS | Contents |
| --- | --- |
| `qemu-arm` | Host executable |
| `include/` | Boost 1.85.0, Protobuf 3.20.3, configured OpenSSL 4.1.0 headers and libusb-1.0 headers |
| `openssl-source/` | OpenSSL source include directory containing `openssl/` for additional headers |
| `lib/` | Target static archives for Protobuf, SSL, crypto and Boost atomic, chrono, filesystem, log, log_setup and thread |
| `gst/` | Development files below the extracted package's `usr/`, including GStreamer 0.10, GLib 2, the armhf GLib configuration and libxml2 headers |
| `runtime/lib/` | Ubuntu armhf loader, glibc 2.15, GStreamer 0.10, GLib and shared dependencies with their soname links |
| `plugins/` | The two ARM plugins `libgstapp.so` and `libgstffmpeg.so` |

[multimedia.sha256](multimedia.sha256) identifies the Ubuntu Precise armhf multimedia packages used for this test. It covers the multimedia stack only. Verify the package files with `sha256sum -c` from their download directory. Keep this legacy stack isolated and use only generated fixtures. The runner checks both plugin digests and creates a fresh GStreamer registry with automatic plugin discovery disabled.

```sh
# Run from receiver/ with ARM_DEPS set as described above.
make arm-test
```

[build.py](build.py) compiles the software decoder, buffer pool and shared I420 packer, then links the receiver and selected AASDK components. The final H.264 delimiter lets the legacy decoder release the last picture. The runner compares all 60 pictures to a fresh FFmpeg decode. Emulation cannot establish hardware decoding speed, installed ABI compatibility, display ownership or a supported deployment path.
