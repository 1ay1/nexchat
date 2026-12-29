/* SPDX-License-Identifier: MIT
 *
 * DH1080, how FiSH clients agree on a key: Diffie-Hellman with a prime of 1080
 * bits everyone shares and generator 2. The Blowfish key is the SHA-256 of the
 * shared number (big-endian, no leading zeros), in the base64 below.
 */

#include <stdlib.h>
#include <string.h>
#include <openssl/bn.h>
#include <openssl/crypto.h>
#include <openssl/sha.h>

#include "dh1080.h"
#include "utils.h"

#define KEY_BYTES 135

static const char prime_hex[] =
    "FBE1022E23D213E8ACFA9AE8B9DFADA3EA6B7AC7A7B7E95AB5EB2DF858921FEADE95E6AC7BE7DE6ADBAB8A783E7AF7A7FA6A2B7B"
    "EB1E72EAE2B72F9FA2BFB2A2EFBEFAC868BADB3E828FA8BADFADA3E4CC1BE7E8AFE85E9698A783EB68FA07A77AB6AD7BEB618ACF"
    "9CA2897EB28A6189EFA07AB99A8A7FA9AE299EFA7BA66DEAFEFBEFBF0B7D8B";

/* Its base64 has no '=': an 'A' at the end says there would have been none. */
static char *encode(const unsigned char *data, size_t len) {
    char *b64 = base64_encode(data, len);
    char *pad = strchr(b64, '=');

    if (pad) {
        *pad = '\0';
        return b64;
    }
    pad = str_printf("%sA", b64);
    free(b64);
    return pad;
}

/* The number in such a string, NULL if it isn't one */
static BIGNUM *decode(const char *b64) {
    size_t len = strlen(b64), bytes_len;
    unsigned char *bytes;
    BIGNUM *number;

    if (len % 4 == 1 && b64[len - 1] == 'A')
        len--;
    if (len == 0 || strspn(b64, BASE64_CHARS) < len)
        return NULL;

    bytes = base64_decode(b64, len, &bytes_len);
    number = BN_bin2bn(bytes, bytes_len, NULL);
    OPENSSL_cleanse(bytes, bytes_len);
    free(bytes);
    return number;
}

bool dh1080_generate_key(char **priv_key, char **pub_key) {
    unsigned char bytes[KEY_BYTES];
    BN_CTX *ctx = BN_CTX_new();
    BIGNUM *p = NULL, *g = BN_new(), *priv = BN_new(), *pub = BN_new();
    bool ok = false;

    if (ctx && g && priv && pub && BN_hex2bn(&p, prime_hex) && BN_set_word(g, 2) && BN_priv_rand_range(priv, p)) {
        BN_set_flags(priv, BN_FLG_CONSTTIME);
        /* always all 135 bytes: other clients refuse a public key that came out shorter */
        if (BN_mod_exp(pub, g, priv, p, ctx) && BN_bn2binpad(pub, bytes, KEY_BYTES) == KEY_BYTES) {
            *pub_key = encode(bytes, KEY_BYTES);
            BN_bn2binpad(priv, bytes, KEY_BYTES);
            *priv_key = encode(bytes, KEY_BYTES);
            OPENSSL_cleanse(bytes, KEY_BYTES);
            ok = true;
        }
    }

    BN_free(pub);
    BN_clear_free(priv);
    BN_free(g);
    BN_free(p);
    BN_CTX_free(ctx);
    return ok;
}

bool dh1080_compute_key(const char *priv_key, const char *pub_key, char **secret_key) {
    unsigned char bytes[KEY_BYTES], hash[SHA256_DIGEST_LENGTH];
    BN_CTX *ctx = BN_CTX_new();
    BIGNUM *p = NULL, *top = NULL, *shared = BN_new();
    BIGNUM *priv = decode(priv_key), *pub = decode(pub_key);
    bool ok = false;

    /* 0, 1 and p-1 would make a secret anyone can guess */
    if (ctx && shared && priv && pub && BN_hex2bn(&p, prime_hex) && (top = BN_dup(p)) && BN_sub_word(top, 1)
        && BN_cmp(pub, BN_value_one()) > 0 && BN_cmp(pub, top) < 0) {
        BN_set_flags(priv, BN_FLG_CONSTTIME);
        if (BN_mod_exp(shared, pub, priv, p, ctx)) {
            SHA256(bytes, BN_bn2bin(shared, bytes), hash);
            *secret_key = encode(hash, sizeof(hash));
            OPENSSL_cleanse(bytes, sizeof(bytes));
            OPENSSL_cleanse(hash, sizeof(hash));
            ok = true;
        }
    }

    BN_free(pub);
    BN_clear_free(priv);
    BN_clear_free(shared);
    BN_free(top);
    BN_free(p);
    BN_CTX_free(ctx);
    return ok;
}
