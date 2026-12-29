// SPDX-License-Identifier: GPL-3.0-or-later
// One Android Open Accessory GET_PROTOCOL query to a selected phone.
// https://source.android.com/docs/core/interaction/accessories/aoa
#include <libusb.h>
#include <iostream>
#include <memory>
#include <stdexcept>
#include <string>

namespace {
struct Selection {
    unsigned bus, address, vendor, product;
};

unsigned decimal(const std::string& value, unsigned limit) {
    if (value.empty() || value.size() > 3 || value.find_first_not_of("0123456789") != std::string::npos)
        throw std::invalid_argument("Expected a decimal USB bus or device number");
    const unsigned n = std::stoul(value, nullptr, 10);
    if (!n || n > limit) throw std::invalid_argument("USB bus or device number out of range");
    return n;
}

Selection parse(const std::string& bus, const std::string& address, const std::string& id) {
    if (id.size() != 9 || id[4] != ':' ||
        (id.substr(0, 4) + id.substr(5)).find_first_not_of("0123456789abcdefABCDEF") != std::string::npos)
        throw std::invalid_argument("Expected four hex digits each for VID and PID");
    return {decimal(bus, 255), decimal(address, 127),
            unsigned(std::stoul(id.substr(0, 4), nullptr, 16)),
            unsigned(std::stoul(id.substr(5), nullptr, 16))};
}

void check(int result, const char* operation) {
    if (result >= 0) return;
    if (result == LIBUSB_ERROR_ACCESS)
        throw std::runtime_error("Permission denied. Check USB access for the selected phone.");
    if (result == LIBUSB_ERROR_NO_DEVICE)
        throw std::runtime_error("Phone disconnected. Check its current address.");
    if (result == LIBUSB_ERROR_PIPE)
        throw std::runtime_error("Device stalled the request. Accessory support is unconfirmed.");
    throw std::runtime_error(std::string(operation) + " failed (" + libusb_error_name(result) + ")");
}

unsigned decode(const unsigned char (&bytes)[2], int length) {
    check(length, "GET_PROTOCOL");
    if (length != 2) throw std::runtime_error("Incomplete GET_PROTOCOL reply");
    const unsigned protocol = bytes[0] | (unsigned(bytes[1]) << 8);
    if (!protocol) throw std::runtime_error("The device reported no accessory protocol");
    return protocol;
}

unsigned probe(const Selection& target) {
    libusb_context* ctx = nullptr;
    check(libusb_init(&ctx), "USB initialization");
    std::unique_ptr<libusb_context, decltype(&libusb_exit)> context(ctx, libusb_exit);
    libusb_device** devices = nullptr;
    const auto count = libusb_get_device_list(ctx, &devices);
    if (count < 0) check(static_cast<int>(count), "USB enumeration");
    auto release = [](libusb_device** list) { libusb_free_device_list(list, 1); };
    std::unique_ptr<libusb_device*, decltype(release)> list(devices, release);
    libusb_device* selected = nullptr;
    for (ssize_t i = 0; i < count; ++i) {
        auto* device = devices[i];
        if (libusb_get_bus_number(device) != target.bus ||
            libusb_get_device_address(device) != target.address) continue;
        if (selected) throw std::runtime_error("Ambiguous USB address");
        selected = device;
    }
    if (!selected) throw std::runtime_error("No device at the selected USB address");
    libusb_device_descriptor descriptor{};
    check(libusb_get_device_descriptor(selected, &descriptor), "USB descriptor lookup");
    if (descriptor.idVendor != target.vendor || descriptor.idProduct != target.product)
        throw std::runtime_error("VID or PID mismatch. No request sent.");
    if (descriptor.bDeviceClass == LIBUSB_CLASS_HUB)
        throw std::runtime_error("Selected device is a USB hub. No request sent.");

    libusb_device_handle* handle = nullptr;
    check(libusb_open(selected, &handle), "Opening selected phone");
    std::unique_ptr<libusb_device_handle, decltype(&libusb_close)> phone(handle, libusb_close);
    unsigned char bytes[2]{};
    constexpr unsigned char deviceVendorIn = 0xc0;
    constexpr unsigned char getProtocol = 51;
    const int length = libusb_control_transfer(handle, deviceVendorIn, getProtocol, 0, 0,
                                               bytes, sizeof(bytes), 1500);
    return decode(bytes, length);
}

void selfTest() {
    const auto target = parse("009", "010", "18D1:2d00");
    if (target.bus != 9 || target.address != 10 || target.vendor != 0x18d1 || target.product != 0x2d00)
        throw std::runtime_error("Selector parsing failed");
    auto reject = [](auto test) {
        try { test(); } catch (const std::exception&) { return; }
        throw std::runtime_error("Expected rejection");
    };
    for (auto bus : {"", "0", "256", "+1", " 2", "1a"}) reject([&]{ parse(bus, "3", "1234:abcd"); });
    for (auto id : {"1234:abc", "0x12:1234", "1234-5678", "1234:ab:g"})
        reject([&]{ parse("1", "3", id); });
    reject([]{ parse("1", "128", "1234:abcd"); });
    const unsigned char valid[2]{2,1}, zero[2]{};
    if (decode(valid, 2) != 0x0102) throw std::runtime_error("Byte order mismatch");
    reject([&]{ decode(valid, 1); });
    reject([&]{ decode(zero, 2); });
    reject([&]{ decode(valid, LIBUSB_ERROR_ACCESS); });
    std::cout << "Offline selector and protocol reply tests passed\n";
}
}

int main(int argc, char** argv) try {
    if (argc == 2 && std::string(argv[1]) == "--self-test") {
        selfTest();
        return 0;
    }
    if (argc != 4) {
        std::cerr << "Usage: aoa-check BUS DEVICE VID:PID | --self-test\n";
        return 2;
    }
    const unsigned version = probe(parse(argv[1], argv[2], argv[3]));
    std::cout << "Android Open Accessory protocol version " << version
              << ". Android Auto projection remains untested.\n";
    return 0;
} catch (const std::exception& e) {
    std::cerr << "AOA check failed. " << e.what() << '\n';
    return 1;
}
