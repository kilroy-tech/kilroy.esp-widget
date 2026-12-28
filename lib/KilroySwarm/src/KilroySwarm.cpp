#include "KilroySwarm.h"

#include <Arduino.h>
#include <new>
#include <stdio.h>
#include <string.h>

extern "C" {
#include <sodium.h>
#include "hdht.h"
}

struct KilroySwarm::Impl {
    struct Peer {
        Impl *owner;
        hdht_stream_t outgoing;
        hdht_stream_t *stream;
        uint8_t key[32];
        bool open;
        bool closing;
    };

    uv_loop_t loop{};
    hdht_t dht{};
    hdht_server_t server{};
    Peer peers[maxPeers]{};
    uint8_t topic[32]{};
    DataCallback dataCallback{};
    PeerCallback peerCallback{};
    LogCallback logCallback{};
    void *context{};
    bool bootstrapPending{};
    bool ready{};
    bool serverStarted{};
    bool listening{};
    bool lookupPending{};
    bool announcePending{};
    bool refreshBootstrap{};
    bool refreshBootstrapAfterPending{};
    bool refreshLookup{};
    bool refreshAnnounce{};
    uint32_t nextBootstrap{};
    uint32_t nextBootstrapRefresh{};
    uint32_t nextLookup{};
    uint32_t nextAnnounce{};

    void log(const char *text, int value = 0) {
        if (!logCallback) return;
        char line[128];
        snprintf(line, sizeof(line), text, value);
        logCallback(context, line);
    }

    static bool due(uint32_t now, uint32_t when) {
        return static_cast<int32_t>(now - when) >= 0;
    }

    Peer *find(const uint8_t *key) {
        for (auto &peer : peers)
            if (peer.stream && memcmp(peer.key, key, 32) == 0) return &peer;
        return nullptr;
    }

    Peer *freePeer() {
        for (auto &peer : peers)
            if (!peer.stream) return &peer;
        return nullptr;
    }

    bool hasOpenPeer() const {
        for (const auto &peer : peers)
            if (peer.open) return true;
        return false;
    }

    static void onData(hdht_stream_t *stream, const uint8_t *data, size_t length) {
        auto *peer = static_cast<Peer *>(stream->data);
        if (peer && !peer->closing && peer->owner->dataCallback)
            peer->owner->dataCallback(peer->owner->context, peer->key, data, length);
    }

    static void onClose(hdht_stream_t *stream, int error) {
        auto *peer = static_cast<Peer *>(stream->data);
        if (!peer) return;
        peer->owner->log("Peer disconnected (%d)", error);
        if (peer->open && peer->owner->peerCallback)
            peer->owner->peerCallback(peer->owner->context, peer->key, false);
        peer->open = false;
        peer->closing = false;
        peer->stream = nullptr;
        peer->owner->nextLookup = millis() + 5000;
    }

    static void onOpen(hdht_stream_t *stream) {
        auto *peer = static_cast<Peer *>(stream->data);
        if (peer->closing) return;
        peer->open = true;
        peer->owner->log("Peer connected");
        if (peer->owner->peerCallback)
            peer->owner->peerCallback(peer->owner->context, peer->key, true);
    }

    static void onConnection(hdht_server_t *server, hdht_stream_t *stream) {
        auto *self = static_cast<Impl *>(server->data);
        if (self->find(stream->remote_public_key)) {
            self->log("Duplicate peer connection rejected");
            hdht_stream_destroy(stream, 0);
            return;
        }
        Peer *peer = self->freePeer();
        if (!peer) {
            self->log("Peer limit reached (%d)", static_cast<int>(maxPeers));
            hdht_stream_destroy(stream, 0);
            return;
        }
        peer->owner = self;
        peer->stream = stream;
        peer->open = false;
        peer->closing = false;
        memcpy(peer->key, stream->remote_public_key, sizeof(peer->key));
        stream->data = peer;
        stream->on_data = onData;
        stream->on_close = onClose;
        stream->on_open = onOpen;
        if (stream->opened) onOpen(stream);
    }

    static void onLookup(hdht_t *, int status, const uint8_t (*keys)[32],
                         size_t count, void *context) {
        auto *self = static_cast<Impl *>(context);
        self->lookupPending = false;
        bool stale = self->refreshLookup;
        self->nextLookup = millis() + (stale ? 0 : self->hasOpenPeer() ? 30000 : 10000);
        self->refreshLookup = false;
        if (stale) return;
        if (status != 0) {
            self->log("Topic lookup failed (%d)", status);
            return;
        }
        self->log("Topic lookup found %d peer(s)", static_cast<int>(count));
        if (count == HDHT_LOOKUP_MAX_PEERS)
            self->log("Topic lookup may be truncated at %d peers", HDHT_LOOKUP_MAX_PEERS);
        for (size_t i = 0; i < count; ++i) {
            if (memcmp(keys[i], self->dht.public_key, 32) == 0 || self->find(keys[i]))
                continue;
            Peer *peer = self->freePeer();
            if (!peer) {
                self->log("Peer limit reached (%d)", static_cast<int>(maxPeers));
                break;
            }
            peer->owner = self;
            peer->stream = &peer->outgoing;
            peer->closing = false;
            memcpy(peer->key, keys[i], 32);
            int rc = hdht_connect(&self->dht, peer->stream, peer->key,
                                  onOpen, onData, onClose, peer);
            if (rc != 0) {
                peer->stream = nullptr;
                self->log("Peer connect failed (%d)", rc);
            }
        }
    }

    static void onAnnounced(hdht_t *, int status, unsigned stored, void *context) {
        auto *self = static_cast<Impl *>(context);
        self->announcePending = false;
        self->nextAnnounce = millis() +
            (self->refreshAnnounce ? 0 : status == 0 ? 600000 : 30000);
        self->refreshAnnounce = false;
        if (status == 0) self->log("Topic announced to %d node(s)", static_cast<int>(stored));
        else self->log("Topic announcement failed (%d)", status);
    }

    static void onListening(hdht_server_t *server, int status) {
        auto *self = static_cast<Impl *>(server->data);
        self->listening = status == 0;
        self->log("Peer listener status: %d", status);
        self->nextAnnounce = millis();
    }

    static void onBootstrap(hdht_t *dht, int status) {
        auto *self = static_cast<Impl *>(dht->data);
        self->bootstrapPending = false;
        if (status != 0) {
            self->log("DHT bootstrap failed (%d)", status);
            self->nextBootstrap = millis() + 10000;
            return;
        }
        self->ready = true;
        self->refreshBootstrap = self->refreshBootstrapAfterPending;
        self->refreshBootstrapAfterPending = false;
        self->nextBootstrap = millis();
        self->nextBootstrapRefresh = millis() + 30000;
        self->log("DHT ready with %d nodes", dht->table_len);
        self->nextLookup = millis();
    }

    void poll() {
        uv_run(&loop, UV_RUN_NOWAIT);
        uint32_t now = millis();
        if (serverStarted && !listening && server.announced_len > 0) {
            listening = true;
            nextAnnounce = now;
            log("Peer listener recovered (%d)", 0);
        }
        if (!ready && !bootstrapPending && due(now, nextBootstrap)) {
            int rc = hdht_bootstrap(&dht, onBootstrap);
            if (rc == 0) bootstrapPending = true;
            else {
                log("DHT bootstrap could not start (%d)", rc);
                nextBootstrap = now + 10000;
            }
        }
        bool connected = hasOpenPeer();
        if (connected) nextBootstrapRefresh = now + 30000;
        if (ready && !bootstrapPending &&
            ((refreshBootstrap && due(now, nextBootstrap)) ||
             (!refreshBootstrap && !connected && due(now, nextBootstrapRefresh)))) {
            refreshBootstrap = true;
            int rc = hdht_bootstrap(&dht, onBootstrap);
            if (rc == 0) {
                bootstrapPending = true;
                log("Refreshing DHT bootstrap");
            } else {
                log("DHT bootstrap could not start (%d)", rc);
                nextBootstrap = now + 10000;
            }
        }
        if (ready && !serverStarted && due(now, nextBootstrap)) {
            int rc = hdht_listen(&dht, &server, dht.public_key, dht.secret_key,
                                 onConnection, onListening, this);
            if (rc != 0) {
                log("Peer listener failed (%d)", rc);
                nextBootstrap = now + 10000;
            } else {
                serverStarted = true;
            }
        }
        if (ready && !lookupPending && due(now, nextLookup)) {
            int rc = hdht_lookup(&dht, topic, onLookup, this);
            if (rc == 0) lookupPending = true;
            else {
                log("Topic lookup could not start (%d)", rc);
                nextLookup = now + (connected ? 30000 : 10000);
            }
        }
        if (listening && !announcePending && due(now, nextAnnounce)) {
            int rc = hdht_announce(&dht, topic, dht.public_key, dht.secret_key,
                                   onAnnounced, this);
            if (rc == 0) announcePending = true;
            else {
                log("Topic announcement could not start (%d)", rc);
                nextAnnounce = now + 30000;
            }
        }
    }

    void networkRestored(const uint8_t localIp[4]) {
        dht.local_addresses_len = 0;
        hdht_add_local_address(&dht, localIp);
        log("Network restored; refreshing swarm discovery");
        for (auto &peer : peers) {
            if (!peer.stream) continue;
            if (peer.closing) continue;
            peer.closing = true;
            if (peer.open) {
                peer.open = false;
                if (peerCallback) peerCallback(context, peer.key, false);
            }
            hdht_stream_destroy(peer.stream, 0);
        }
        if (serverStarted) server.refresh = true;
        refreshBootstrap = true;
        refreshBootstrapAfterPending = bootstrapPending;
        refreshLookup = lookupPending;
        refreshAnnounce = announcePending;
        nextBootstrap = nextLookup = nextAnnounce = millis();
    }
};

KilroySwarm::KilroySwarm() : impl_(nullptr) {}

bool KilroySwarm::begin(const char *name, const uint8_t seed[32],
                        const uint8_t localIp[4], DataCallback onData,
                        PeerCallback onPeer, LogCallback onLog, void *context) {
    if (impl_ || !name || !*name || !seed || !localIp || !onData || !onLog) return false;
    Impl *state = new (std::nothrow) Impl{};
    if (!state) return false;
    state->dataCallback = onData;
    state->peerCallback = onPeer;
    state->logCallback = onLog;
    state->context = context;
    if (sodium_init() < 0 || uv_loop_init(&state->loop) != 0) {
        delete state;
        return false;
    }
    crypto_hash_sha256(state->topic, reinterpret_cast<const unsigned char *>(name), strlen(name));
    hdht_opts_t options{};
    options.seed = seed;
    int rc = hdht_init(&state->dht, &state->loop, &options);
    if (rc != 0) {
        state->log("DHT initialization failed (%d)", rc);
        delete state;
        return false;
    }
    state->dht.data = state;
    hdht_add_local_address(&state->dht, localIp);
    impl_ = state;
    return true;
}

void KilroySwarm::poll() {
    if (impl_) impl_->poll();
}

void KilroySwarm::networkRestored(const uint8_t localIp[4]) {
    if (impl_ && localIp) impl_->networkRestored(localIp);
}

KilroySwarm::BroadcastResult KilroySwarm::broadcast(const uint8_t *data, size_t length) {
    BroadcastResult result{impl_ && data && length > 0, 0, 0};
    if (!result.valid) return result;
    for (auto &peer : impl_->peers) {
        if (!peer.open || !peer.stream) continue;
        ++result.peers;
        int rc = hdht_stream_write(peer.stream, data, length);
        if (rc == 0) ++result.queued;
        else impl_->log("Peer write failed (%d)", rc);
    }
    return result;
}
