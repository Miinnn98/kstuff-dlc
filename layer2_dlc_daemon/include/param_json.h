// layer2_dlc_daemon/include/param_json.h — Minimal param.json parser
#pragma once

#include <stddef.h>

/*
 * Extract a string value for JSON key `key` from `json_buf[0..json_len)`
 * into `out_val[0..out_cap)`.
 * Returns 0 on success, -1 if key is missing or malformed.
 */
int dlc_json_get_string(const char *json_buf, size_t json_len,
                        const char *key, char *out_val, size_t out_cap);

/*
 * Parse `"titleId"` and optional `"contentId"` from PS5 `sce_sys/param.json`.
 * Returns 0 if title_id was extracted, -1 otherwise.
 */
int dlc_parse_param_json(const char *json_buf, size_t json_len,
                         char *title_id_out, size_t title_cap,
                         char *content_id_out, size_t content_cap);
