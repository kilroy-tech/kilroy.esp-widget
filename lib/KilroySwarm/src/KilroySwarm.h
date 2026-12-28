#pragma once

#include <stddef.h>
#include <stdint.h>

class KilroySwarm {
public:
    static constexpr size_t maxPeers = 8;

    using DataCallback = void (*)(void *context, const uint8_t peer[32],
                                  const uint8_t *data, size_t length);
    using PeerCallback = void (*)(void *context, const uint8_t peer[32], bool connected);
    using LogCallback = void (*)(void *context, const char *message);

    struct BroadcastResult {
        bool valid;
        size_t peers;
        size_t queued;
    };

    KilroySwarm();
    ~KilroySwarm() = delete;
    KilroySwarm(const KilroySwarm &) = delete;
    KilroySwarm &operator=(const KilroySwarm &) = delete;

    // Call begin and poll from the same task after Wi-Fi is connected.
    // The instance and callbacks must remain alive for the life of that task.
    bool begin(const char *name, const uint8_t seed[32], const uint8_t localIp[4],
               DataCallback onData, PeerCallback onPeer, LogCallback onLog, void *context);
    void poll();
    // Call on the swarm task after Wi-Fi reconnects or its local IPv4 address changes.
    void networkRestored(const uint8_t localIp[4]);
    // Queues a copy of the bytes on each open peer stream; not a delivery receipt.
    BroadcastResult broadcast(const uint8_t *data, size_t length);

private:
    struct Impl;
    Impl *impl_;
};
