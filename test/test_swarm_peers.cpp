#include <cassert>
#include <cstring>

#include "../lib/KilroySwarm/src/KilroySwarm.cpp"

namespace {
uint32_t now;
hdht_t *dht;
hdht_server_t *server;
hdht_ready_cb bootstrapCallback;
hdht_connection_cb connectionCallback;
void (*listeningCallback)(hdht_server_t *, int);
hdht_lookup_cb lookupCallback;
void *lookupContext;
hdht_announce_cb announceCallback;
void *announceContext;
hdht_stream_t *streams[KilroySwarm::maxPeers + 1];
size_t connects;
size_t writes;
size_t opens;
size_t closes;
size_t rejected;
size_t lookups;
size_t announcements;
size_t bootstraps;
uint8_t lastIp[4];
hdht_stream_t *failedWrite;
}

uint32_t millis() { return now; }

extern "C" {
int sodium_init() { return 0; }
int crypto_hash_sha256(unsigned char *out, const unsigned char *, unsigned long long) {
    memset(out, 0, 32);
    return 0;
}
int uv_loop_init(uv_loop_t *) { return 0; }
int uv_run(uv_loop_t *, int) { return 0; }
int hdht_init(hdht_t *state, uv_loop_t *, const hdht_opts_t *) {
    dht = state;
    dht->public_key[0] = 255;
    return 0;
}
void hdht_add_local_address(hdht_t *state, const uint8_t *ip) {
    assert(state->local_addresses_len == 0);
    state->local_addresses_len = 1;
    memcpy(lastIp, ip, sizeof(lastIp));
}
int hdht_bootstrap(hdht_t *, hdht_ready_cb callback) {
    ++bootstraps;
    bootstrapCallback = callback;
    return 0;
}
int hdht_listen(hdht_t *, hdht_server_t *listener, const uint8_t *, const uint8_t *,
                hdht_connection_cb onConnection, void (*onListening)(hdht_server_t *, int),
                void *context) {
    server = listener;
    server->data = context;
    connectionCallback = onConnection;
    listeningCallback = onListening;
    return 0;
}
int hdht_lookup(hdht_t *, const uint8_t *, hdht_lookup_cb callback, void *context) {
    ++lookups;
    lookupCallback = callback;
    lookupContext = context;
    return 0;
}
int hdht_announce(hdht_t *, const uint8_t *, const uint8_t *, const uint8_t *,
                  hdht_announce_cb callback, void *context) {
    ++announcements;
    announceCallback = callback;
    announceContext = context;
    return 0;
}
int hdht_connect(hdht_t *, hdht_stream_t *stream, const uint8_t *key,
                 hdht_stream_open_cb onOpen, hdht_stream_data_cb onData,
                 hdht_stream_close_cb onClose, void *context) {
    assert(connects < sizeof(streams) / sizeof(streams[0]));
    streams[connects++] = stream;
    memcpy(stream->remote_public_key, key, 32);
    stream->data = context;
    stream->on_open = onOpen;
    stream->on_data = onData;
    stream->on_close = onClose;
    return 0;
}
int hdht_stream_write(hdht_stream_t *stream, const uint8_t *, size_t) {
    ++writes;
    return stream == failedWrite ? -1 : 0;
}
void hdht_stream_destroy(hdht_stream_t *, int) { ++rejected; }
}

void onData(void *, const uint8_t *, const uint8_t *, size_t) {}
void onPeer(void *, const uint8_t *, bool connected) { connected ? ++opens : ++closes; }
void onLog(void *, const char *) {}

int main() {
    KilroySwarm *swarm = new KilroySwarm;
    const uint8_t seed[32]{};
    const uint8_t ip[4]{};
    assert(swarm->begin("test", seed, ip, onData, onPeer, onLog, nullptr));
    swarm->poll();
    assert(bootstrapCallback);
    bootstrapCallback(dht, 0);
    swarm->poll();
    listeningCallback(server, 0);
    swarm->poll();
    assert(lookupCallback);

    uint8_t keys[KilroySwarm::maxPeers + 2][32]{};
    keys[0][0] = 255;
    for (size_t i = 1; i < sizeof(keys) / sizeof(keys[0]); ++i)
        keys[i][0] = static_cast<uint8_t>(i);
    lookupCallback(dht, 0, keys, sizeof(keys) / sizeof(keys[0]), lookupContext);
    assert(connects == KilroySwarm::maxPeers);

    const uint8_t payload[] = "message";
    auto result = swarm->broadcast(payload, sizeof(payload));
    assert(result.valid && result.peers == 0 && result.queued == 0);
    for (size_t i = 0; i < connects; ++i) streams[i]->on_open(streams[i]);
    assert(opens == KilroySwarm::maxPeers);
    result = swarm->broadcast(payload, sizeof(payload));
    assert(result.peers == KilroySwarm::maxPeers && result.queued == KilroySwarm::maxPeers);
    assert(writes == KilroySwarm::maxPeers);

    failedWrite = streams[5];
    result = swarm->broadcast(payload, sizeof(payload));
    assert(result.peers == KilroySwarm::maxPeers && result.queued == KilroySwarm::maxPeers - 1);
    failedWrite = nullptr;

    hdht_stream_t incoming{};
    memcpy(incoming.remote_public_key, keys[1], 32);
    connectionCallback(server, &incoming);
    memcpy(incoming.remote_public_key, keys[KilroySwarm::maxPeers + 1], 32);
    connectionCallback(server, &incoming);
    assert(rejected == 2);

    streams[0]->on_close(streams[0], 0);
    assert(closes == 1);
    now += 5001;
    swarm->poll();
    lookupCallback(dht, 0, &keys[KilroySwarm::maxPeers + 1], 1, lookupContext);
    assert(connects == KilroySwarm::maxPeers + 1);
    streams[KilroySwarm::maxPeers]->on_open(streams[KilroySwarm::maxPeers]);
    result = swarm->broadcast(payload, sizeof(payload));
    assert(result.peers == KilroySwarm::maxPeers && result.queued == KilroySwarm::maxPeers);

    now += 30000;
    swarm->poll();
    assert(lookups == 3 && announcements == 1);
    const uint8_t newIp[4]{192, 168, 1, 42};
    swarm->networkRestored(newIp);
    assert(memcmp(lastIp, newIp, sizeof(lastIp)) == 0);
    assert(server->refresh);
    assert(closes == KilroySwarm::maxPeers + 1);
    result = swarm->broadcast(payload, sizeof(payload));
    assert(result.peers == 0);
    streams[1]->on_open(streams[1]);
    assert(opens == KilroySwarm::maxPeers + 1);
    lookupCallback(dht, 0, &keys[1], 1, lookupContext);
    announceCallback(dht, 0, 1, announceContext);
    swarm->poll();
    assert(lookups == 4 && announcements == 2 && bootstraps == 2);
    bootstrapCallback(dht, -1);
    now += 9999;
    swarm->poll();
    assert(bootstraps == 2);
    ++now;
    swarm->poll();
    assert(bootstraps == 3);
    bootstrapCallback(dht, 0);
    assert(connects == KilroySwarm::maxPeers + 1);
    for (size_t i = 1; i < KilroySwarm::maxPeers; ++i)
        streams[i]->on_close(streams[i], 0);
    streams[KilroySwarm::maxPeers]->on_close(streams[KilroySwarm::maxPeers], 0);
    assert(closes == KilroySwarm::maxPeers + 1);
    now += 29999;
    swarm->poll();
    assert(bootstraps == 3);
    ++now;
    swarm->poll();
    assert(bootstraps == 4);
    swarm->networkRestored(newIp);
    bootstrapCallback(dht, 0);
    swarm->poll();
    assert(bootstraps == 5);
    lookupCallback(dht, 0, nullptr, 0, lookupContext);
    swarm->poll();
    lookupCallback(dht, 0, nullptr, 0, lookupContext);
    size_t beforeRetry = lookups;
    now += 9999;
    swarm->poll();
    assert(lookups == beforeRetry);
    ++now;
    swarm->poll();
    assert(lookups == beforeRetry + 1);
}
