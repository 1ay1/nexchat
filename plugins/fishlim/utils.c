/*

  Copyright (c) 2020 <bakasura@protonmail.ch>

  Permission is hereby granted, free of charge, to any person obtaining a copy
  of this software and associated documentation files (the "Software"), to deal
  in the Software without restriction, including without limitation the rights
  to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
  copies of the Software, and to permit persons to whom the Software is
  furnished to do so, subject to the following conditions:

  The above copyright notice and this permission notice shall be included in
  all copies or substantial portions of the Software.

  THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
  IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
  FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
  AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
  LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
  OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN
  THE SOFTWARE.

*/

#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "utils.h"
#include "fish.h"

void *xcalloc(size_t size) {
    void *mem = calloc(1, size ? size : 1);

    if (!mem)
        abort();
    return mem;
}

/* Up to len bytes of str, less if it ends before */
char *str_ndup(const char *str, size_t len) {
    const char *end = memchr(str, '\0', len);
    size_t used = end ? (size_t) (end - str) : len;

    return memcpy(xcalloc(used + 1), str, used);
}

char *str_printf(const char *format, ...) {
    va_list args;
    char *str;
    int len;

    va_start(args, format);
    len = vsnprintf(NULL, 0, format, args);
    va_end(args);
    if (len < 0)
        abort();

    str = xcalloc(len + 1);
    va_start(args, format);
    vsnprintf(str, len + 1, format, args);
    va_end(args);
    return str;
}

char *base64_encode(const unsigned char *data, size_t len) {
    char *b64 = xcalloc((len + 2) / 3 * 4 + 1), *out = b64;
    size_t i;

    for (i = 0; i < len; i += 3) {
        uint32_t v = (uint32_t) data[i] << 16 | (i + 1 < len ? data[i + 1] << 8 : 0) | (i + 2 < len ? data[i + 2] : 0);

        *out++ = BASE64_CHARS[v >> 18];
        *out++ = BASE64_CHARS[v >> 12 & 63];
        *out++ = i + 1 < len ? BASE64_CHARS[v >> 6 & 63] : '=';
        *out++ = i + 2 < len ? BASE64_CHARS[v & 63] : '=';
    }
    return b64;
}

/* Up to len characters or the first that isn't base64: the '=' may be missing */
unsigned char *base64_decode(const char *b64, size_t len, size_t *out_len) {
    unsigned char *data = xcalloc(len / 4 * 3 + 3);
    const char *digit;
    uint32_t bits = 0;
    int have = 0;
    size_t i;

    *out_len = 0;
    for (i = 0; i < len && b64[i] && (digit = strchr(BASE64_CHARS, b64[i])); i++) {
        bits = bits << 6 | (uint32_t) (digit - BASE64_CHARS);
        have += 6;
        if (have >= 8) {
            have -= 8;
            data[(*out_len)++] = bits >> have & 0xFF;
        }
    }
    return data;
}

/* The bytes of the UTF-8 character at s, 0 if there's no valid one */
static int utf8_char_len(const unsigned char *s) {
    int len = *s < 0x80 ? 1 : *s >= 0xC2 && *s < 0xE0 ? 2 : (*s & 0xF0) == 0xE0 ? 3 : *s >= 0xF0 && *s < 0xF5 ? 4 : 0;
    int i;

    for (i = 1; i < len; i++) {
        if ((s[i] & 0xC0) != 0x80)
            return 0;
    }
    /* too long for what they say, surrogates, past U+10FFFF */
    if ((*s == 0xE0 && s[1] < 0xA0) || (*s == 0xED && s[1] > 0x9F) || (*s == 0xF0 && s[1] < 0x90) || (*s == 0xF4 && s[1] > 0x8F))
        return 0;
    return len;
}

static bool utf8_valid(const char *str) {
    while (*str) {
        int len = utf8_char_len((const unsigned char *) str);

        if (!len)
            return false;
        str += len;
    }
    return true;
}

/**
 * Calculate the length of Base64-encoded string
 *
 * @param plaintext_len Size of clear text to encode
 * @return Size of encoded string
 */
unsigned long base64_len(size_t plaintext_len) {
    int length_unpadded = (4 * plaintext_len) / 3;
    /* Add padding */
    return length_unpadded % 4 != 0 ? length_unpadded + (4 - length_unpadded % 4) : length_unpadded;
}

/**
 * Calculate the length of BlowcryptBase64-encoded string
 *
 * @param plaintext_len Size of clear text to encode
 * @return Size of encoded string
 */
unsigned long base64_fish_len(size_t plaintext_len) {
    int length_unpadded = (12 * plaintext_len) / 8;
    /* Add padding */
    return length_unpadded % 12 != 0 ? length_unpadded + (12 - length_unpadded % 12) : length_unpadded;
}

/**
 * Calculate the length of fish-encrypted string in CBC mode
 *
 * @param plaintext_len  Size of clear text to encode
 * @return Size of encoded string
 */
unsigned long cbc_len(size_t plaintext_len) {
    /*IV + DATA + Zero Padding */
    return base64_len(8 + (plaintext_len % 8 != 0 ? plaintext_len + 8 - (plaintext_len % 8) : plaintext_len));
}

/**
 * Calculate the length of fish-encrypted string in ECB mode
 *
 * @param plaintext_len  Size of clear text to encode
 * @return Size of encoded string
 */
unsigned long ecb_len(size_t plaintext_len) {
    return base64_fish_len(plaintext_len);
}

/**
 * Calculate the length of encrypted string in 'mode' mode
 *
 * @param plaintext_len Length of plaintext
 * @param mode          Encryption mode
 * @return Size of encoded string
 */
unsigned long encoded_len(size_t plaintext_len, enum fish_mode mode) {
    switch (mode) {

        case FISH_CBC_MODE:
            return cbc_len(plaintext_len);
            break;

        case FISH_ECB_MODE:
            return ecb_len(plaintext_len);
    }

    return 0;
}

/**
 * Determine the maximum length of plaintext for a 'max_len' limit taking care the overload of encryption
 *
 * @param max_len   Limit for plaintext
 * @param mode      Encryption mode
 * @return Maximum allowed plaintext length
 */
int max_text_command_len(size_t max_len, enum fish_mode mode) {
    int len;

    for (len = max_len; encoded_len(len, mode) > max_len; --len);
    return len;
}

/**
 * Iterate over 'data' in chunks of 'max_chunk_len' taking care the UTF-8 characters
 *
 * @param data              Data to iterate
 * @param max_chunk_len     Size of biggest chunk
 * @param [out] chunk_len   Current chunk length
 * @return Pointer to current chunk position or NULL if not have more chunks
 */
const char *foreach_utf8_data_chunks(const char *data, int max_chunk_len, int *chunk_len) {
    int data_len, last_chunk_len = 0;

    if (!*data) {
        return NULL;
    }

    /* Last chunk of data */
    data_len = strlen(data);
    if (data_len <= max_chunk_len) {
        *chunk_len = data_len;
        return data;
    }

    *chunk_len = 0;
    const char *utf8_character = data;

    /* Not valid UTF-8, but maybe valid text, just split into max length */
    if (!utf8_valid(data)) {
        *chunk_len = max_chunk_len;
        return utf8_character;
    }

    while (*utf8_character && *chunk_len <= max_chunk_len) {
        last_chunk_len = *chunk_len;
        utf8_character += utf8_char_len((const unsigned char *) utf8_character);
        *chunk_len = utf8_character - data;
    }

    /* We need the previous length before overflow the limit */
    *chunk_len = last_chunk_len;

    return utf8_character;
}
