// layer2_dlc_daemon/src/param_json.c — Minimal param.json parser

#include "param_json.h"

#include <ctype.h>
#include <string.h>

int dlc_json_get_string(const char *json_buf, size_t json_len,
                        const char *key, char *out_val, size_t out_cap) {
    if (!json_buf || !key || !out_val || out_cap == 0) {
        return -1;
    }
    size_t key_len = strlen(key);
    if (key_len == 0 || json_len < key_len + 4) {
        return -1;
    }

    for (size_t i = 0; i + key_len + 2 < json_len; i++) {
        if (json_buf[i] != '"') {
            continue;
        }
        if (memcmp(json_buf + i + 1, key, key_len) != 0) {
            continue;
        }
        if (json_buf[i + 1 + key_len] != '"') {
            continue;
        }
        size_t pos = i + 2 + key_len;
        while (pos < json_len && isspace((unsigned char)json_buf[pos])) {
            pos++;
        }
        if (pos >= json_len || json_buf[pos] != ':') {
            continue;
        }
        pos++;
        while (pos < json_len && isspace((unsigned char)json_buf[pos])) {
            pos++;
        }
        if (pos >= json_len || json_buf[pos] != '"') {
            continue;
        }
        pos++;
        size_t out_len = 0;
        while (pos < json_len && json_buf[pos] != '"') {
            if (json_buf[pos] == '\\' && pos + 1 < json_len) {
                pos++;
            }
            if (out_len + 1 >= out_cap) {
                return -1;
            }
            out_val[out_len++] = json_buf[pos++];
        }
        if (pos >= json_len || json_buf[pos] != '"') {
            return -1;
        }
        out_val[out_len] = '\0';
        return 0;
    }
    return -1;
}

int dlc_parse_param_json(const char *json_buf, size_t json_len,
                         char *title_id_out, size_t title_cap,
                         char *content_id_out, size_t content_cap) {
    if (!title_id_out || title_cap == 0) {
        return -1;
    }
    title_id_out[0] = '\0';
    if (content_id_out && content_cap > 0) {
        content_id_out[0] = '\0';
    }

    if (dlc_json_get_string(json_buf, json_len, "titleId", title_id_out, title_cap) != 0) {
        return -1;
    }
    if (content_id_out && content_cap > 0) {
        (void)dlc_json_get_string(json_buf, json_len, "contentId", content_id_out, content_cap);
    }
    return 0;
}
