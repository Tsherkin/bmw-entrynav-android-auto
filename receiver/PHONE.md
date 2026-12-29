<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# PC phone checks

Run these commands from `receiver/` on Linux. The two optional checks use a phone you control and a trusted PC. Neither requires a car. They stop before authentication, video and audio.

## Test offline first

With Make, a C++14 compiler, pkg-config, libusb 1.0 development files and Python 3.11 or later installed, run

```sh
make phone-tools-test
```

The C++ self-test checks USB selection and reply parsing. The Python tests simulate adb and the socket, including failures and forwarding cleanup. No phone or adb installation is needed for these tests.

## Check USB accessory support

Use `lsusb` to identify your phone. If it has no stable USB address, try a known data cable and another direct port. Only continue once you can identify the phone. Substitute the current decimal bus and device numbers and hexadecimal vendor and product IDs from `lsusb`.

```sh
make build/aoa-check
./build/aoa-check BUS DEVICE VID:PID
```

The tool checks the address and IDs, then sends one [Android Open Accessory GET_PROTOCOL query](https://source.android.com/docs/core/interaction/accessories/aoa). It leaves the phone in its current USB mode. A positive response confirms accessory protocol support only.

## Check the Android Auto version

This separate check uses `adb` from your `PATH`. It works independently of the USB accessory check.

1. Connect the phone over USB, enable USB debugging in Android developer options and authorize the PC on the phone. Alternatively, use [Android wireless debugging](https://developer.android.com/tools/adb#connect-to-a-device-over-wi-fi) on a trusted network. Wireless debugging is separate from wireless Android Auto pairing.
2. Follow [Google's head unit server instructions](https://developer.android.com/training/cars/testing/dhu#connection-adb). Enable Android Auto developer mode, start the head unit server on the phone and keep the screen unlocked.
3. Run `make phone-version`. If adb lists multiple devices, set `ANDROID_SERIAL` to select the authorized phone. Keep device IDs and pairing codes private.
4. After testing, stop the head unit server and disable debugging if you no longer need it.

The tool requests a temporary local forward to the phone's port 5277, sends a version 1.1 request and reads one control reply. It checks that the mapping still matches before removing it. If cleanup fails, inspect `adb forward --list` locally.

A successful result means the phone replied with status zero and version 1.1 or 1.7. The check stops before TLS. It does not test a full Android Auto session.
