# Architecture research

## Evidence boundary

The target is first-generation **HU_ENTRYNAV**, a Linux/GENIVI platform. It is distinct from NBT, NBT EVO and the later HU_ENTRYNAV2/EntryEvo. Supplier labels such as EN1/EN2 are not interchangeable with BMW's head-unit family names. [BMW's 2014 description](https://www.press.bmwgroup.com/global/article/detail/T0194311EN/bmw-group-recognises-suppliers-for-best-innovations?language=en) establishes the Linux family; the observations below come from the owner's offline comparison-image research.

Two comparison releases were studied locally. They are not a complete backup or an exact image of the installed unit. Their software can suggest interfaces without establishing fitted hardware, runtime permissions or live behavior.

| Area | Observed in comparison artifacts | Still unverified |
| --- | --- | --- |
| CPU/ABI | ELF32 little-endian ARM, ARMv7, VFP register arguments; legacy glibc runtime | Exact installed libraries, CPU features, free RAM, sustained load |
| Graphics | X11, EGL/OpenGL ES and GENIVI layer-management components; Tegra renderer evidence | Permission to create/present surfaces, focus ownership, coexistence with stock HMI |
| Video | NVIDIA OpenMAX H.264 component and legacy GStreamer adapter | Installed decoder behavior, buffer layout/ownership, resize/drain timing and throughput |
| Audio | ALSA/JACK and a routing manager with application, navigation and speech paths | Live route activation, focus policy, microphone ownership, clock drift |
| USB | Host-controller stack, stock accessory-mode implementation and libusb interfaces | Physical routing, interface permissions, coexistence with the stock phone service |
| Input | Stock HMI/controller and interprocessor interfaces investigated | A supported event subscription and safe handoff back to BMW |
| Startup | Lifecycle, permissions and integrity mechanisms examined statically | Supported application launch, persistence, complete rollback |

An Android-format boot container is packaging evidence, not proof that the unit runs Android. A library export is not proof that its function works in an arbitrary process. Static configuration is not the live system state.

## Proposed receiver boundaries — hypothesis

```mermaid
flowchart LR
    Phone[Android phone] --> Transport[USB transport and accessory discovery]
    Transport --> Session[Authentication and projection session]
    Session --> Video[H.264 decode and bounded picture queue]
    Video --> Display[EntryNav display and focus adapter]
    Session --> Audio[PCM conversion and bounded audio queue]
    Audio --> Routing[EntryNav audio routing adapter]
    Mic[Microphone adapter] --> Session
    Input[iDrive event adapter] --> Session
```

These are intended responsibilities, not a working data path. Wired transport is a useful first hypothesis; Wi-Fi hardware and wireless projection must not be assumed. No adapter currently establishes safe ownership of stock BMW resources.

The [public receiver](../receiver/README.md) exercises the path from a simulated peer through encrypted transport, decoding, display focus and input. The wider private lab also tests bounded media handoff, decoded-frame retention, resizing and microphone fixtures. ARM QEMU experiments use public userspace libraries and software rendering. They reduce algorithm and ABI uncertainty but do not validate BMW's hardware drivers or a real phone.

## Porting decisions to resolve

1. Match the exact target ABI and dependencies without replacing shared libraries used by BMW applications.
2. Compare direct OpenMAX and the existing GStreamer path using explicit buffer lifetime, crop/stride, EOS and resize requirements.
3. Keep decoder backpressure bounded while audio and control messages continue progressing.
4. Define audio focus, warning/call priority, microphone release and display restoration before hardware testing.
5. Establish a supported execution route and recovery evidence before proposing deployment.

The public source subset is a reusable baseline for media handling, not an implementation of this whole architecture.
