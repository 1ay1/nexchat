/* SPDX-License-Identifier: MIT */
#ifndef DH1080_H
#define DH1080_H

#include <stdbool.h>

/* Both give strings to free(), and nothing when they return false. */
bool dh1080_generate_key(char **priv_key, char **pub_key);
bool dh1080_compute_key(const char *priv_key, const char *pub_key, char **secret_key);

#endif
