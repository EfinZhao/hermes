// Brings up the network chosen in menuconfig (hermes > Network): Wi-Fi station, QEMU Ethernet, or
// none. ESP32 only; the link itself (link_udp.h) is plain sockets and doesn't care which.
#pragma once

namespace hermes::network {

// Called from the event task whenever the interface gets (true) or loses (false) its IP address.
using StateFn = void (*)(bool up);

// Starts the network and returns at once; `on_change` reports when it is usable. Returns false if
// it can't start (e.g. no Wi-Fi network name set). Sockets can be made as soon as this returns.
bool start(StateFn on_change);

}  // namespace hermes::network
