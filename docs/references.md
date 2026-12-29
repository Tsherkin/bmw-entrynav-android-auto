# Research references and credits

Updated 29 December 2026. External projects are listed for attribution and reproducibility. Upstream contents and license terms can change; inspect a pinned revision before importing code.

| Reference | Why it matters | Applicability and license boundary |
| --- | --- | --- |
| [BMW: Supplier Innovation Award 2014](https://www.press.bmwgroup.com/global/article/detail/T0194311EN/bmw-group-recognises-suppliers-for-best-innovations?language=en) | Identifies the first-generation Linux/GENIVI EntryNav platform. | Family-level description, not this unit's hardware inventory. |
| [Sq00ky / Supra-iDrive6-Android-Auto (NBT-AAD)](https://github.com/Sq00ky/Supra-iDrive6-Android-Auto) | Independent native Android Auto work for BMW iDrive 6 and Supra. | Separate platform. Its [license](https://github.com/Sq00ky/Supra-iDrive6-Android-Auto/blob/main/LICENSE.md) is PolyForm Noncommercial 1.0.0, with required notices. No code, patches or binaries imported here. |
| [TurboCode NBT EVO Android Auto installer](https://turbocode.shop/nbt-evo-android-auto/) | Installation tooling for the independent NBT-AAD project. | Targets compatible NBT EVO/iDrive 6; requires existing SSH access. Free availability is not a redistribution license or EntryNav compatibility claim. No installer/code bundled. |
| [OpenAuto, Michal Szwaj / f1x.studio](https://github.com/f1xpl/openauto) | Android Auto head-unit emulator; media and service architecture reference. | Upstream states GPLv3. Raspberry Pi-specific graphics/decoder integration is not an EntryNav driver. No upstream source bundled. |
| [AASDK](https://github.com/f1xpl/aasdk/tree/046b3b381595509d0939fa84b14a90978f46ff63) | External protocol implementation used by the [receiver](../receiver/README.md). | The [patch](../receiver/aasdk.patch) targets the pinned revision. See [NOTICE](../NOTICE). The standalone media and phone checks run independently. |
| [Scapy BMW HSFZ](https://scapy.readthedocs.io/en/latest/api/scapy.contrib.automotive.bmw.hsfz.html) | Framing and diagnostic transport reference. | Also exposes active network operations; no Scapy source or active APIs used in the public tool. |
| [Khronos OpenMAX IL](https://registry.khronos.org/OpenMAX-IL/) | Public decoder API specifications. | Does not establish BMW component availability, ABI compatibility or runtime permissions. |
| [JACK API](https://jackaudio.org/api/) | Audio callback, port and routing concepts. | Stock focus and routing policy remain target-specific. |
| [Android Open Accessory](https://source.android.com/docs/core/interaction/accessories/protocol) | USB accessory transport background. | Accessory mode is not proof of Android Auto negotiation or stock service coexistence. |
| [COVESA wayland-ivi-extension](https://github.com/COVESA/wayland-ivi-extension) | Current IVI display ecosystem reference. | Do not assume a modern Wayland stack matches the older X11/GENIVI comparison runtime. |

NBT-AAD and TurboCode are credited separately: the receiver project and an installer are distinct works. This repository's GPL license grants no rights over either. Public source availability alone is not permission to relicense code. Preserve upstream copyright and license requirements whenever a future contribution legitimately introduces third-party material.
