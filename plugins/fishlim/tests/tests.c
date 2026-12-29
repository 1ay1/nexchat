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

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "dh1080.h"
#include "fish.h"
#include "irc.h"
#include "keystore.h"
#include "plugin_hexchat.h"
#include "utils.h"

#define CHECK(cond) \
    do { \
        if (!(cond)) { \
            printf("FAIL: %s:%d: %s\n", __FILE__, __LINE__, #cond); \
            exit(1); \
        } \
    } while (0)
#define CHECK_STR(a, b) CHECK(strcmp(a, b) == 0)

/* What the plugin gives the key store */
#define KEYSTORE_FILE "fishlim-test.conf"

char *get_config_filename(void) {
    return str_printf("%s", KEYSTORE_FILE);
}

int irc_nick_cmp(const char *a, const char *b) {
    while (*a && (*a | 32) == (*b | 32))
        a++, b++;
    return *a - *b;
}

/**
 * Auxiliary function: Generate a random string
 * @param out Preallocated string to fill
 * @param len Size of bytes to fill
 */
static void
random_string(char *out, size_t len)
{
    size_t i = 0;

    for (i = 0; i < len; ++i) {
        out[i] = 1 + rand() % 255;
    }

    out[len] = 0;
}

/**
 * Check encrypt and decrypt in ECB mode
 */
static void
test_ecb(void)
{
    char *b64 = NULL;
    char *de = NULL;
    int key_len, message_len = 0;
    char key[57];
    char message[1000];

    /* Generate key 32–448 bits (Yes, I start with 8 bits) */
    for (key_len = 1; key_len < 57; ++key_len) {

        random_string(key, key_len);

        for (message_len = 1; message_len < 1000; ++message_len) {
            random_string(message, message_len);

            /* Encrypt */
            b64 = fish_encrypt(key, key_len, message, message_len, FISH_ECB_MODE);
            CHECK(b64);

            /* Decrypt */
            /* Linear */
            de = fish_decrypt_str(key, key_len, b64, FISH_ECB_MODE);
            CHECK_STR(de, message);
            free(de);
	
            /* Mixed */
            de = fish_decrypt_str(key, key_len, b64, FISH_ECB_MODE);
            CHECK_STR(de, message);
            free(de);

            free(b64);
        }
    }
}

/**
 * Check encrypt and decrypt in CBC mode
 */
static void
test_cbc(void)
{
    char *b64 = NULL;
    char *de = NULL;
    int key_len, message_len = 0;
    char key[57];
    char message[1000];

    /* Generate key 32–448 bits (Yes, I start with 8 bits) */
    for (key_len = 1; key_len < 57; ++key_len) {

        random_string(key, key_len);

        for (message_len = 1; message_len < 1000; ++message_len) {
            random_string(message, message_len);

            /* Encrypt */
            b64 = fish_encrypt(key, key_len, message, message_len, FISH_CBC_MODE);
            CHECK(b64);

            /* Decrypt */
            /* Linear */
            de = fish_decrypt_str(key, key_len, b64, FISH_CBC_MODE);
            CHECK_STR(de, message);
            free(de);

            free(b64);
        }
    }
}

/**
 * Check the calculation of final length from an encoded string in Base64
 */
static void
test_base64_len (void)
{
    char *b64 = NULL;
    char message[1000];
    int message_end = sizeof (message) - 1;

    random_string(message, message_end);

    for (; message_end >= 0; --message_end) {
        message[message_end] = '\0'; /* Truncate instead of generating new strings */
        b64 = base64_encode((const unsigned char *) message, message_end);
        CHECK(b64);
        CHECK(strlen(b64) == base64_len(message_end));
        free(b64);
    }
}

/**
 * Check the calculation of final length from an encoded string in BlowcryptBase64
 */
static void
test_base64_fish_len (void)
{
    char *b64 = NULL;
    int message_len = 0;
    char message[1000];

    for (message_len = 1; message_len < 1000; ++message_len) {
        random_string(message, message_len);
        b64 = fish_base64_encode(message, message_len);
        CHECK(b64);
        CHECK(strlen(b64) == base64_fish_len(message_len));
        free(b64);
    }
}

/**
 * Check the calculation of final length from an encrypted string in ECB mode
 */
static void
test_base64_ecb_len(void)
{
    char *b64 = NULL;
    int key_len, message_len = 0;
    char key[57];
    char message[1000];

    /* Generate key 32–448 bits (Yes, I start with 8 bits) */
    for (key_len = 1; key_len < 57; ++key_len) {

        random_string(key, key_len);

        for (message_len = 1; message_len < 1000; ++message_len) {
            random_string(message, message_len);
            b64 = fish_encrypt(key, key_len, message, message_len, FISH_ECB_MODE);
            CHECK(b64);
            CHECK(strlen(b64) == ecb_len(message_len));
            free(b64);
        }
    }
}

/**
 * Check the calculation of final length from an encrypted string in CBC mode
 */
static void
test_base64_cbc_len(void)
{
    char *b64 = NULL;
    int key_len, message_len = 0;
    char key[57];
    char message[1000];

    /* Generate key 32–448 bits (Yes, I start with 8 bits) */
    for (key_len = 1; key_len < 57; ++key_len) {

        random_string(key, key_len);

        for (message_len = 1; message_len < 1000; ++message_len) {
            random_string(message, message_len);
            b64 = fish_encrypt(key, key_len, message, message_len, FISH_CBC_MODE);
            CHECK(b64);
            CHECK(strlen(b64) == cbc_len(message_len));
            free(b64);
        }
    }
}

/**
 * Check the calculation of length limit for a plaintext in each encryption mode
 */
static void
test_max_text_command_len(void)
{
    int max_encoded_len, plaintext_len;
    enum fish_mode mode;

    for (max_encoded_len = 0; max_encoded_len < 10000; ++max_encoded_len) {
        for (mode = FISH_ECB_MODE; mode <= FISH_CBC_MODE; ++mode) {
            plaintext_len = max_text_command_len(max_encoded_len, mode);
            CHECK(encoded_len(plaintext_len, mode) <= (unsigned long) max_encoded_len);
        }
    }
}

/**
 * Check the calculation of length limit for a plaintext in each encryption mode
 */
static void
test_foreach_utf8_data_chunks(void)
{
    char chunks[1001] = "";
    int  max_chunks_len, chunks_len;
    char ascii_message[1001];
    char *data_chunk = NULL;

    max_chunks_len = 2 + rand() % 299;
    random_string(ascii_message, 1000);

    data_chunk = ascii_message;

    while (foreach_utf8_data_chunks(data_chunk, max_chunks_len, &chunks_len)) {
        CHECK(chunks_len > 0 && chunks_len <= max_chunks_len);
        memcpy(chunks + (data_chunk - ascii_message), data_chunk, chunks_len);
        /* Next chunk */
        data_chunk += chunks_len;
    }
    /* Check data loss */
    CHECK_STR(chunks, ascii_message);

    /* never in the middle of a character */
    CHECK(foreach_utf8_data_chunks("a\u00e9\u20ac\U0001F600", 5, &chunks_len) && chunks_len == 3);
    CHECK(foreach_utf8_data_chunks("\u20ac\U0001F600", 6, &chunks_len) && chunks_len == 3);
    CHECK(foreach_utf8_data_chunks("\U0001F600!", 5, &chunks_len) && chunks_len == 5);
}

/* Made with the DH1080 code this one replaced: A's private and public key, B's, and their secret */
static const char *dh1080_vectors[][5] = {
    {"I1aYUujJr6JQ32cVQGpWbfWSAwU9+OzhWd9UjJNNUF0e7J3LTaw/VpsBx6ANCjDPoku2fk+FRNmFKNKj8XWklgkGFAfn6SDVaImxft4jp3mbsOgEnRDqtxvqI6syi4V7HjFFln16Qn5RjTgu6HiIxQx6HkZfV8+cbVtlSlfxJXjLMIwSKQAeA",
     "bqnjZngj04oH4aHpB+lvJva7iQ9gsmcopBiJ7jJRkeb++yJLG1YpyLJXjOl6sXkhAbkyTkPplNCSAX4y8LEBsE4N1hwl1Mdvas6SnUwGa3jGtiRI2SKKkwpfx5EwT+AJ38AYCt6iok7CvjExAcRn6NSo+vygWyl4kJVMtAgD34D3mXn4wYzfA",
     "NK0LuukpbYL2+OhuMXDGjHCmqj2AwBUHAqzJcHAdacTSaGJTRWoClH9aDFrJAoEG8+KF5ohTmwcIDAzgmza2r0O/IalWDqoIyRIAYd9PorepoZaPu95oPExOKNx8qkxUPxVtRp3DsCXg/kM37gBFYX3m9Wy1jSfosVijw3RozWQvMcO2Aov0A",
     "VhF7regYMfvK7W3VQ9iYH2K0k9sY3p0BeCZ2NcPjiGUN+y8I4pD/+Dsgfe9rE38D3GygEnhcZxnloOy1jHtJ2QFosnzMWcnvbt1q7MebBpzZq7ZkF83hO1su7uiNkjrM6y8R0Wtmj1GTxIlrqMBNPSOHOk9oTR1lPRSxFjrBZ/21i/Zyb3q4A",
     "aueYKpR0zhNXv9ZpIKWUl4tRsMkgD+dHqQrUpnF5hbs"},
    /* the shared number has a zero byte in front */
    {"IqqQ7sUUSn9uRquICxvQ8J8VIFXuThQ0UFhxEQN1Ix9iDmnpZBoBQHGKjd9zoqespIIJesG0u/oEf0BRv9JG1rBFAImJgFEw6k6tyH0FkF/K9OrrUPUEswkhSH5Kl0fO02Z/pIQhd+AeAA+UO91c4+JkHUEWx8earqBbAQV6XyZTbyaeMViQA",
     "aGnX0HOpyHOL4e8Apgf0f0aIgNuOomzX9EMydtfhhF7USe5bGxB1XIZ21Zp+I9hi731bll7gDpqWWPTp9iiNj5/ddsTMDtyXDhF5zB4PVTlLtde+s2zpGTdTINZfWeHdp9st8M501HWfksqFb12hqfrMbXmCctG8mQ4qy5IB5csZh31czKoZA",
     "OES9DSBdoyTZ44pnNhh326x+UI05QzqlIO53fxbq30WmuLdDo4eyCcqPwuprBWkMggsRfm+U4e+4CVRDvLUsSxElsKFhaINjp0jP2taYzHoNhJdvCULgnUzYVyEVf39JxeYT4IS3yKDAQU4fE5FLjVeq1I+NHAayYqMG8iwPaDuxxifPLM5oA",
     "vtwhfBcB+VfMefT0JCpaIuGFzQqnNcXWYYG/ydRjPUv/zmMoeP+0rqthBrjnsRitel0//ibujX5USVVLkrLE82GDsgpMcrErSOovIXYJ9rUIfKkSfRAZlpSfrJNFiDL3oHrgWDdGARyO5NcMOdshgKwTb7BJkhjGIUZPQ+7VWg/5hRJRpDv4A",
     "JFqKoprce7KA5T+/XSd2q2e10rOsuLorr6l7UfC42M4"},
    /* A public key a byte shorter than the prime */
    {"Jy8UnWrzoUqfmX9FSgaHFioI6+b17lcb/0uiNe0FtD7CuCGebE2xSDT39X9mM/b65s9+1/KZ1vhhCWUoANmBcvY9zUM/JyB71j82AG6csgNjHp3C1M/z8trld0LBoGkubg7bgkt6p+6FXNLHlKlv1tatBOa9TeVXynjHxzKu1tdm801vFF6mA",
     "J3MKv1UtupJpk5pfTlMJgM18iqdFNc16kk2kG2fjcSpc+UvIb6ja36aRIgDVujAV6WcwauVhSi4tw/q6Aft2ZSl3Ha6h6xEoSrAzmgq5bobV5nZ31sXLjJ4l8LjqcP5ndk1SnSJOJYSRSVZ0D9Rcphx9MAkkePWZK6tf+NICT4IcmkpnqEE",
     "I4oeT2tkO3ivGpzNgYS6CA2UDwS5ToN0YYRtSgwzphQyeS7KI82L9RXZiuq0827278YxinPix/nNjO1oQSg4lQ2M7NjDOcoKFBZTpSOJF+WZDgXk4YR8rI6AEMCBGSlQI0KZdeD+VBsm5xO+h6cBymfTMlwmx5FCz3EUP6WfkZfVUFPGz9ikA",
     "Fo9LeHO7x71FYlTZwCwQy/RiaKjcngRPvhdj0HmyRbEAmFZ/ULfK0RiHaIiWGlEblGHIjy5zXS6bZ6kgTDicoFYjvfg9ZC7waJiWX7R6Mh9SmH4zboIfs2nV5P3REULNWZe+6jQ8NyGLam5I+kTcuutNqG56SziKRzAsQiTUvaArhs/DeoO7A",
     "tubXP87XZgfit+xc2uuC/yfmuhQQYL6Y2Z6fOuxnUIY"},
};

/**
 * Check that both sides get the secret other clients would
 */
static void
test_dh1080(void)
{
    char *priv_a, *pub_a, *priv_b, *pub_b, *secret_a, *secret_b;
    size_t i;

    for (i = 0; i < sizeof(dh1080_vectors) / sizeof(*dh1080_vectors); ++i) {
        const char **v = dh1080_vectors[i];

        CHECK(dh1080_compute_key(v[0], v[3], &secret_a));
        CHECK(dh1080_compute_key(v[2], v[1], &secret_b));
        CHECK_STR(secret_a, v[4]);
        CHECK_STR(secret_b, v[4]);
        free(secret_a);
        free(secret_b);
    }

    for (i = 0; i < 50; ++i) {
        CHECK(dh1080_generate_key(&priv_a, &pub_a));
        CHECK(dh1080_generate_key(&priv_b, &pub_b));
        CHECK(strlen(pub_a) == 181 && strlen(pub_b) == 181);
        CHECK(dh1080_compute_key(priv_a, pub_b, &secret_a));
        CHECK(dh1080_compute_key(priv_b, pub_a, &secret_b));
        CHECK_STR(secret_a, secret_b);
        free(priv_a), free(pub_a), free(priv_b), free(pub_b), free(secret_a), free(secret_b);
    }

    /* not base64, nothing, 0 and 1 */
    CHECK(!dh1080_compute_key(dh1080_vectors[0][0], "not a key!", &secret_a));
    CHECK(!dh1080_compute_key(dh1080_vectors[0][0], "", &secret_a));
    CHECK(!dh1080_compute_key(dh1080_vectors[0][0], "AAAA", &secret_a));
    CHECK(!dh1080_compute_key(dh1080_vectors[0][0], "AAAB", &secret_a));
}

static void
write_keystore(const char *text)
{
    FILE *file = fopen(KEYSTORE_FILE, "wb");

    CHECK(file && fputs(text, file) >= 0 && fclose(file) == 0);
}

static void
check_key(const char *nick, const char *key, enum fish_mode mode)
{
    enum fish_mode found_mode;
    char *found = keystore_get_key(nick, &found_mode);

    CHECK(found);
    CHECK_STR(found, key);
    CHECK(found_mode == mode);
    free(found);
}

/**
 * Check the key store: its file is the one GKeyFile wrote
 */
static void
test_keystore(void)
{
    enum fish_mode mode;
    char start[64];
    FILE *file;

    remove(KEYSTORE_FILE);
    CHECK(!keystore_get_key("bob", &mode));
    CHECK(!keystore_delete_nick("bob"));

    /* by hand: comments, spaces, a key that isn't encrypted, escapes */
    write_keystore("# mine\n[#Chan]\nkey = plain\\skey\nmode=2\n\n[~x!]\nkey=other\n");
    check_key("#chan", "plain key", FISH_CBC_MODE);
    check_key("[x]", "other", FISH_ECB_MODE);

    CHECK(keystore_store_key("Bob", "s3cret", FISH_CBC_MODE));
    CHECK(keystore_store_key("[x]", "new key", FISH_ECB_MODE));
    check_key("bob", "s3cret", FISH_CBC_MODE);
    check_key("[X]", "new key", FISH_ECB_MODE);
    check_key("#chan", "plain key", FISH_CBC_MODE);

    CHECK(keystore_delete_nick("BOB"));
    CHECK(!keystore_delete_nick("bob"));
    CHECK(!keystore_get_key("bob", &mode));
    check_key("[x]", "new key", FISH_ECB_MODE);

    file = fopen(KEYSTORE_FILE, "rb");
    CHECK(file && fgets(start, sizeof(start), file));
    CHECK_STR(start, "# mine\n");
    fclose(file);
    remove(KEYSTORE_FILE);
}

/**
 * Check a message to someone with a key, cut in lines that fit
 */
static void
test_encrypt_for_nick(void)
{
    enum fish_mode mode;
    char message[1000], *text;
    char **list, **item;
    size_t len = 0;

    memset(message, 'x', sizeof(message) - 1);
    message[sizeof(message) - 1] = '\0';
    write_keystore("[ecb]\nkey=one\n[cbc]\nkey=two\nmode=2\n");

    CHECK(!fish_encrypt_for_nick("nobody", message, &mode, 60));
    for (int i = 0; i < 2; ++i) {
        const char *nick = i ? "cbc" : "ecb";

        list = fish_encrypt_for_nick(nick, message, &mode, 60);
        CHECK(list && list[0] && list[1]);
        CHECK(mode == (i ? FISH_CBC_MODE : FISH_ECB_MODE));
        for (item = list, len = 0; *item; ++item) {
            CHECK(strlen(*item) + 60 <= 510);
            text = fish_decrypt_from_nick(nick, *item, &mode);
            CHECK(text && strspn(text, "x") == strlen(text));
            len += strlen(text);
            free(text);
        }
        CHECK(len == strlen(message));
        fish_free_list(list);
    }
    remove(KEYSTORE_FILE);
}

int
main(void)
{
    static const struct {
        const char *name;
        void (*run)(void);
    } tests[] = {
        {"ecb", test_ecb},
        {"cbc", test_cbc},
        {"base64_len", test_base64_len},
        {"base64_fish_len", test_base64_fish_len},
        {"base64_ecb_len", test_base64_ecb_len},
        {"base64_cbc_len", test_base64_cbc_len},
        {"max_text_command_len", test_max_text_command_len},
        {"foreach_utf8_data_chunks", test_foreach_utf8_data_chunks},
        {"dh1080", test_dh1080},
        {"keystore", test_keystore},
        {"encrypt_for_nick", test_encrypt_for_nick},
    };
    unsigned seed = (unsigned) time(NULL);
    size_t i;

    setvbuf(stdout, NULL, _IONBF, 0);
    printf("seed %u\n", seed);
    srand(seed);

    CHECK(fish_init());
    for (i = 0; i < sizeof(tests) / sizeof(*tests); ++i) {
        tests[i].run();
        printf("ok: %s\n", tests[i].name);
    }
    fish_deinit();
    return 0;
}
