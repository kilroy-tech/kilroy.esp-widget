#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define HDHT_LOOKUP_MAX_PEERS 32
#define UV_RUN_NOWAIT 0

typedef struct { int unused; } uv_loop_t;
typedef struct hdht_s hdht_t;
typedef struct hdht_server_s hdht_server_t;
typedef struct hdht_stream_s hdht_stream_t;

typedef void (*hdht_stream_open_cb)(hdht_stream_t *);
typedef void (*hdht_stream_data_cb)(hdht_stream_t *, const uint8_t *, size_t);
typedef void (*hdht_stream_close_cb)(hdht_stream_t *, int);
typedef void (*hdht_ready_cb)(hdht_t *, int);
typedef void (*hdht_connection_cb)(hdht_server_t *, hdht_stream_t *);
typedef void (*hdht_lookup_cb)(hdht_t *, int, const uint8_t (*)[32], size_t, void *);
typedef void (*hdht_announce_cb)(hdht_t *, int, unsigned, void *);

struct hdht_s {
    void *data;
    uint8_t public_key[32];
    uint8_t secret_key[64];
    int table_len;
    uint8_t local_addresses_len;
};

struct hdht_server_s {
    void *data;
    int announced_len;
    bool refresh;
};

struct hdht_stream_s {
    void *data;
    uint8_t remote_public_key[32];
    bool opened;
    hdht_stream_open_cb on_open;
    hdht_stream_data_cb on_data;
    hdht_stream_close_cb on_close;
};

typedef struct { const uint8_t *seed; } hdht_opts_t;

int uv_loop_init(uv_loop_t *);
int uv_run(uv_loop_t *, int);
int hdht_init(hdht_t *, uv_loop_t *, const hdht_opts_t *);
void hdht_add_local_address(hdht_t *, const uint8_t *);
int hdht_bootstrap(hdht_t *, hdht_ready_cb);
int hdht_listen(hdht_t *, hdht_server_t *, const uint8_t *, const uint8_t *,
                hdht_connection_cb, void (*)(hdht_server_t *, int), void *);
int hdht_lookup(hdht_t *, const uint8_t *, hdht_lookup_cb, void *);
int hdht_announce(hdht_t *, const uint8_t *, const uint8_t *, const uint8_t *,
                  hdht_announce_cb, void *);
int hdht_connect(hdht_t *, hdht_stream_t *, const uint8_t *, hdht_stream_open_cb,
                 hdht_stream_data_cb, hdht_stream_close_cb, void *);
int hdht_stream_write(hdht_stream_t *, const uint8_t *, size_t);
void hdht_stream_destroy(hdht_stream_t *, int);
