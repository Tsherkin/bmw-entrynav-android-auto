# SPDX-License-Identifier: GPL-3.0-or-later
"""Cross-build the optional QEMU test with externally supplied public armhf dependencies."""
import os
from pathlib import Path
import subprocess as sp
import sys

BUILD = Path("build").resolve()
SDK = BUILD / "aasdk"
PROTO = BUILD / "generated"
ZIG = [sys.executable, "-B", "-m", "ziglang"]
TARGET = ["-target", "arm-linux.3.1.10-gnueabihf.2.15",
          "-mcpu=cortex_a9-neon-d32-vfp3-vfp3sp-fp16+vfp3d16",
          "-mfloat-abi=hard", "-marm", "-O2", "-g0", "-pthread"]


def compile_zig(driver, *args):
    env = dict(os.environ, ZIG_GLOBAL_CACHE_DIR=str(BUILD / "zig-global"),
               ZIG_LOCAL_CACHE_DIR=str(BUILD / "zig-local"))
    sp.run([*ZIG, driver, *TARGET, *args], check=True, env=env)


def include(paths):
    return [arg for path in paths for arg in ("-isystem", path)]


def main():
    root = Path(os.environ["ARM_DEPS"]).resolve()
    gst = root / "gst"
    ccflags = include([gst / "include" / name for name in ("gstreamer-0.10", "glib-2.0", "libxml2")]
                      + [gst / "lib/arm-linux-gnueabihf/glib-2.0/include"])
    objects = []
    for path in ("arm/gst010_cpu_decoder.c", "arm/gst010_video_bridge.c",
                 "../src/i420_pack.c", "arm/i420_output_pool.c"):
        obj = BUILD / (Path(path).stem + "-arm.o")
        compile_zig("cc", "-std=c11", "-I../src", *ccflags, "-c", path, "-o", obj)
        objects.append(obj)

    # Build just the AASDK channels and transports used by the synthetic receiver.
    sources = ["Transport/SSLWrapper", "Transport/Transport", "Transport/DataSink",
               "Transport/USBTransport", "Common/Data", "Error/Error", "IO/IOContextWrapper",
               "Channel/ServiceChannel", "Channel/Control/ControlServiceChannel",
               "Channel/Input/InputServiceChannel"]
    inputs = [SDK / "src" / (name + ".cpp") for name in sources]
    for folder in ("Messenger", "Channel/AV"):
        inputs.extend(sorted(p for p in (SDK / "src" / folder).glob("*.cpp")
                             if not p.name.endswith(".ut.cpp")))
    headers = [root / "include", SDK / "include", PROTO, root / "openssl-source",
               root / "include/libusb-1.0"]
    libraries = [root / "lib" / ("lib" + n + ".a") for n in
                 ("protobuf", "ssl", "crypto", "boost_atomic", "boost_chrono", "boost_filesystem",
                  "boost_log", "boost_log_setup", "boost_thread")]
    dynamic = ["-l:lib" + name + ".so.0" for name in
               ("gstapp-0.10", "gstvideo-0.10", "gstreamer-0.10", "gobject-2.0", "glib-2.0")]
    compile_zig("c++", "-std=c++17", "-Wl,--hash-style=sysv", "-DENTRYNAV_ARM_TEST",
                "-Isession", "-Iarm", "-I../src", *include(headers), "receiver.cpp", *inputs,
                *sorted((PROTO / "aasdk_proto").glob("*.pb.cc")), *libraries, *objects,
                "-L", root / "runtime/lib", *dynamic, "-lrt", "-lm", "-ldl",
                "-o", BUILD / "receiver-arm")


if __name__ == "__main__":
    main()
