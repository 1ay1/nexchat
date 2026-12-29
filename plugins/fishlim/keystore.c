/*

  Copyright (c) 2010 Samuel Lidén Borell <samuel@kodafritt.se>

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

#ifdef _WIN32
#include <windows.h>
#else
#include <fcntl.h>
#include <unistd.h>
#endif
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "irc.h"
#include "fish.h"
#include "keystore.h"
#include "plugin_hexchat.h"
#include "utils.h"

/* What the keys are encrypted with in the file. Silly default value... */
static const char keystore_password[] = "blowinikey";

/*
 * The key store file, addon_fishlim.conf, is one section for each nick or channel:
 *
 *     [#channel]
 *     key=+OK *<the key, encrypted>
 *     mode=2
 *
 * It's kept as text: what we don't change stays as it was, comments included.
 */

#ifdef _WIN32
static wchar_t *wide(const char *str) {
    int len = MultiByteToWideChar(CP_UTF8, 0, str, -1, NULL, 0);
    wchar_t *out = xcalloc((len + 1) * sizeof(wchar_t));

    MultiByteToWideChar(CP_UTF8, 0, str, -1, out, len);
    return out;
}
#endif

static FILE *open_file(const char *filename, bool write) {
#ifdef _WIN32
    wchar_t *name = wide(filename);
    FILE *file = _wfopen(name, write ? L"wb" : L"rb");

    free(name);
    return file;
#else
    /* only for the user: anyone who reads it has the keys */
    int fd = write ? open(filename, O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0600) : open(filename, O_RDONLY | O_CLOEXEC);

    return fd < 0 ? NULL : fdopen(fd, write ? "wb" : "rb");
#endif
}

static bool replace_file(const char *from, const char *to) {
#ifdef _WIN32
    wchar_t *wfrom = wide(from), *wto = wide(to);
    bool ok = MoveFileExW(wfrom, wto, MOVEFILE_REPLACE_EXISTING) != 0;

    free(wfrom);
    free(wto);
    return ok;
#else
    return rename(from, to) == 0;
#endif
}

/* The text of the file, empty if there's none yet; NULL if it's there and can't be read */
static char *load_keystore(void) {
    char *filename = get_config_filename();
    FILE *file = open_file(filename, false);
    bool missing = !file && errno == ENOENT;
    char *text = NULL;
    long size;

    free(filename);
    if (!file)
        return missing ? xcalloc(1) : NULL;

    if (fseek(file, 0, SEEK_END) == 0 && (size = ftell(file)) >= 0 && fseek(file, 0, SEEK_SET) == 0) {
        text = xcalloc(size + 1);
        if (fread(text, 1, size, file) != (size_t) size) {
            free(text);
            text = NULL;
        }
    }
    fclose(file);
    return text;
}

/* Written next to it and then renamed, so a full disk doesn't cost the keys there are */
static bool save_keystore(const char *text) {
    char *filename = get_config_filename();
    char *temp = str_printf("%s.new", filename);
    FILE *file;
    bool ok = false;

    remove(temp);
    file = open_file(temp, true);
    if (file) {
        ok = fputs(text, file) >= 0;
        ok = fclose(file) == 0 && ok;
        ok = ok && replace_file(temp, filename);
        if (!ok)
            remove(temp);
    }

    free(temp);
    free(filename);
    return ok;
}

static const char *next_line(const char *line) {
    line += strcspn(line, "\n");
    return *line ? line + 1 : line;
}

static const char *skip_blanks(const char *str) {
    return str + strspn(str, " \t");
}

/* The name in a "[name]" line, NULL if the line is something else */
static char *section_name(const char *line) {
    size_t len;

    line = skip_blanks(line);
    if (*line != '[')
        return NULL;
    len = strcspn(++line, "]\n");
    return line[len] == ']' ? str_ndup(line, len) : NULL;
}

/* The value of a "item=value" line, NULL if it's another one's */
static char *item_value(const char *line, const char *item) {
    size_t len = strlen(item);
    char *value, *in, *out;

    line = skip_blanks(line);
    if (strncmp(line, item, len) != 0)
        return NULL;
    line = skip_blanks(line + len);
    if (*line != '=')
        return NULL;
    line = skip_blanks(line + 1);
    value = str_ndup(line, strcspn(line, "\r\n"));

    /* \s \n \t \r \\ as desktop files write them */
    for (in = out = value; *in; in++) {
        if (*in == '\\' && in[1]) {
            in++;
            *out++ = *in == 's' ? ' ' : *in == 'n' ? '\n' : *in == 't' ? '\t' : *in == 'r' ? '\r' : *in;
        } else {
            *out++ = *in;
        }
    }
    *out = '\0';
    return value;
}

static char *escape_nickname(const char *nick) {
    char *escaped = str_printf("%s", nick);
    char *p = escaped;

    while (*p) {
        if (*p == '[')
            *p = '~';
        else if (*p == ']')
            *p = '!';

        ++p;
    }

    return escaped;
}

/**
 * Gets a value for a nick/channel from addon_fishlim.conf, whatever the
 * case it's written in there.
 */
static char *get_nick_value(const char *text, const char *nick, const char *item) {
    const char *line;
    char *result = NULL, *section = NULL;
    bool found = false;

    for (line = text; *line; line = next_line(line)) {
        char *name = section_name(line);

        if (name) {
            /* the first that matches, and the same one again if it goes on further down */
            found = section ? !strcmp(name, section) : !irc_nick_cmp(name, nick);
            if (found && !section)
                section = name;
            else
                free(name);
        } else if (found) {
            char *value = item_value(line, item);

            if (value) {
                free(result);
                result = value;
            }
        }
    }

    free(section);
    return result;
}


/**
 * Extracts a key from the key store file.
 */
char *keystore_get_key(const char *nick, enum fish_mode *mode) {
    char *text, *escaped_nick, *value, *key_mode, *decrypted;
    const char *encrypted;
    enum fish_mode encrypted_mode = FISH_ECB_MODE;

    if (!nick || !(text = load_keystore()))
        return NULL;

    /* Get the key */
    escaped_nick = escape_nickname(nick);
    value = get_nick_value(text, escaped_nick, "key");
    key_mode = get_nick_value(text, escaped_nick, "mode");
    free(text);
    free(escaped_nick);

    /* Determine cipher mode */
    *mode = key_mode && *key_mode == '2' ? FISH_CBC_MODE : FISH_ECB_MODE;
    free(key_mode);

    /* Key is stored in plaintext */
    if (!value || strncmp(value, "+OK ", 4) != 0)
        return value;

    /* Key is encrypted */
    encrypted = value + 4;
    if (*encrypted == '*') {
        ++encrypted;
        encrypted_mode = FISH_CBC_MODE;
    }
    decrypted = fish_decrypt_str(keystore_password, strlen(keystore_password), encrypted, encrypted_mode);
    free(value);
    return decrypted;
}

/**
 * Is there a key, usable or not? If the file can't be read there may be one:
 * then it's yes, so that nothing goes out in the clear.
 */
bool keystore_has_key(const char *nick) {
    char *text, *escaped_nick, *value;
    bool found;

    if (!nick)
        return false;
    if (!(text = load_keystore()))
        return true;

    escaped_nick = escape_nickname(nick);
    value = get_nick_value(text, escaped_nick, "key");
    free(text);
    free(escaped_nick);
    found = value != NULL;
    free(value);
    return found;
}

/**
 * Deletes a nick and the associated key in the text of the key store file.
 */
static bool delete_nick(char *text, const char *nick) {
    const char *line, *next;
    char *out = text;
    bool in_nick = false, ok = false;

    for (line = text; *line; line = next) {
        char *name = section_name(line);

        if (name) {
            in_nick = !irc_nick_cmp(name, nick);
            ok = ok || in_nick;
            free(name);
        }
        next = next_line(line);
        if (!in_nick) {
            memmove(out, line, next - line);
            out += next - line;
        }
    }

    *out = '\0';
    return ok;
}

/**
 * Sets a key in the key store file.
 */
bool keystore_store_key(const char *nick, const char *key, enum fish_mode mode) {
    char *text, *escaped_nick, *encrypted, *new_text;
    size_t len;
    bool ok = false;

    if (!nick || !*nick || !(text = load_keystore()))
        return false;

    /* Remove old key */
    escaped_nick = escape_nickname(nick);
    delete_nick(text, escaped_nick);

    /* Add new key, after an empty line */
    encrypted = fish_encrypt(keystore_password, strlen(keystore_password), key, strlen(key), FISH_CBC_MODE);
    if (encrypted) {
        len = strlen(text);
        new_text = str_printf("%s%s%s[%s]\nkey=+OK *%s\nmode=%d\n", text,
                              len && text[len - 1] != '\n' ? "\n" : "",
                              len && !(len > 1 && text[len - 1] == '\n' && text[len - 2] == '\n') ? "\n" : "",
                              escaped_nick, encrypted, mode);
        ok = save_keystore(new_text);
        free(new_text);
        free(encrypted);
    }

    free(text);
    free(escaped_nick);
    return ok;
}

/**
 * Deletes a nick from the key store.
 */
bool keystore_delete_nick(const char *nick) {
    char *text, *escaped_nick;
    bool ok;

    if (!nick || !(text = load_keystore()))
        return false;

    escaped_nick = escape_nickname(nick);
    ok = delete_nick(text, escaped_nick) && save_keystore(text);
    free(text);
    free(escaped_nick);
    return ok;
}
