#pragma once

#include <stddef.h>

int sodium_init();
int crypto_hash_sha256(unsigned char *out, const unsigned char *in, unsigned long long length);
