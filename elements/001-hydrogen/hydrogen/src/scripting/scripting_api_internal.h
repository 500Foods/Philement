/*
 * Scripting Subsystem - Host API Internal Prototypes
 *
 * This header declares the implementation functions that back the H.*
 * host API. The declarations are kept separate from scripting_api.h so
 * the public header only exposes the install entry points, while every
 * function remains non-static and directly testable from Unity tests.
 *
 * Functions are grouped by the source file that defines them. Include
 * this header from any implementation file that needs cross-file
 * prototypes and from Unity tests that exercise individual helpers.
 */

#ifndef HYDROGEN_SCRIPTING_SCRIPTING_API_INTERNAL_H
#define HYDROGEN_SCRIPTING_SCRIPTING_API_INTERNAL_H

// Third-party headers
#include <lua.h>
#include <jansson.h>

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

// Project headers
#include <src/api/auth/auth_service.h>
#include <src/database/dbqueue/dbqueue.h>
#include <src/payload/payload.h>
#include <src/api/auth/oidc_rp/oidc_rp_http.h>
#include <src/mailrelay/mailrelay_repository.h>
#include "scoreboard.h"
#include "scripting_handle.h"

#ifdef __cplusplus
extern "C" {
#endif

// ----------------------------------------------------------------------------
// scripting_api_log.c
// ----------------------------------------------------------------------------

int H_lua_log_at_level(lua_State* L, int priority);
int H_lua_log_trace(lua_State* L);
int H_lua_log_debug(lua_State* L);
int H_lua_log_info(lua_State* L);
int H_lua_log_warn(lua_State* L);
int H_lua_log_error(lua_State* L);
int H_lua_log_fatal(lua_State* L);

// ----------------------------------------------------------------------------
// scripting_api_system.c
// ----------------------------------------------------------------------------

int H_lua_system_uptime(lua_State* L);
int H_lua_system_now(lua_State* L);
int H_lua_system_now_iso(lua_State* L);
int H_lua_system_instance_id(lua_State* L);
int H_lua_system_version(lua_State* L);
int H_lua_system_info(lua_State* L);

int H_lua_gc_collect(lua_State* L);
int H_lua_gc_step(lua_State* L);
int H_lua_gc_count(lua_State* L);
int H_lua_gc_isrunning(lua_State* L);

int H_lua_set_current_state(lua_State* L);
int H_lua_set_result(lua_State* L);
int H_lua_set_result_json(lua_State* L);
int H_lua_sleep(lua_State* L);
int H_lua_shutdown_requested(lua_State* L);

// ----------------------------------------------------------------------------
// scripting_api_scoreboard.c
// ----------------------------------------------------------------------------

Scoreboard* resolve_active_scoreboard(lua_State* L);
void push_scoreboard_entry_as_table(lua_State* L, const ScoreboardEntry* e);
int H_lua_scoreboard_list(lua_State* L);
int H_lua_scoreboard_get(lua_State* L);
int H_lua_scoreboard_submit(lua_State* L);
int H_lua_scoreboard_cancel(lua_State* L);
int H_lua_scoreboard_prune_terminal(lua_State* L);

bool split_module_name(const char* name, char** group_out, char** script_out);
bool payload_lua_path(const char* module, char* out, size_t out_len, bool as_init);
const PayloadFile* payload_lua_open(const char* path);
int H_lua_payload_searcher(lua_State* L);
int H_lua_package_searcher(lua_State* L);

// ----------------------------------------------------------------------------
// scripting_api_json.c
// ----------------------------------------------------------------------------

/* depth > this fails H.json.encode and H.json.decode. */
#define H_LUA_JSON_MAX_DEPTH 64

/* Highest index a tagged array may use. A higher index fails encode
 * before the array is allocated, so a hole cannot force a huge alloc. */
#define H_LUA_JSON_MAX_ARRAY 1000000

#define H_LUA_JSON_ARRAY_MT "H.json.array"
#define H_LUA_JSON_NULL_KEY "H.json.null"

#define H_LUA_JSON_ERR_ENCODE "encode failed"
#define H_LUA_JSON_ERR_MISSING "missing value"
#define H_LUA_JSON_ERR_BAD_JSON "bad json"
#define H_LUA_JSON_ERR_DECODE "decode failed"
#define H_LUA_JSON_ERR_BAD_TABLE "bad table"
#define H_LUA_JSON_ERR_ARRAY "array unavailable"

char* H_lua_params_to_json(lua_State* L, int arg);
char* H_lua_table_to_json_string(lua_State* L, int arg);
json_t* H_lua_value_to_json(lua_State* L, int idx, int depth);
json_t* H_lua_tagged_array_to_json(lua_State* L, int idx, int depth);
void push_json_value_as_lua(lua_State* L, json_t* val);
void push_json_object_as_table(lua_State* L, json_t* obj);
void push_json_array_as_table(lua_State* L, json_t* arr);
void H_lua_inject_job_params(lua_State* L, const char* params_json);
int H_lua_build_result_table(lua_State* L, const char* data_json, int affected_rows);

// ----------------------------------------------------------------------------
// scripting_api_json_host.c
// ----------------------------------------------------------------------------

bool H_lua_json_is_null(lua_State* L, int idx);
bool H_lua_json_table_is_array(lua_State* L, int idx);
bool H_lua_json_push_value(lua_State* L, json_t* val, int depth);
int H_lua_json_null_tostring(lua_State* L);
int H_lua_json_encode(lua_State* L);
int H_lua_json_decode(lua_State* L);
int H_lua_json_array(lua_State* L);

// ----------------------------------------------------------------------------
// scripting_api_str.c, scripting_api_str_case.c,
// scripting_api_str_decomp.c, scripting_api_str_ccc.c
// ----------------------------------------------------------------------------

#define H_LUA_STR_ERR_BAD_STRING "bad string"
#define H_LUA_STR_ERR_BAD_UTF8 "bad utf8"
#define H_LUA_STR_ERR_BAD_URL "bad url"
#define H_LUA_STR_ERR_NOMEM "out of memory"
#define H_STR_FOLD_MAX_DEPTH 8

bool H_str_pair_find(const uint32_t* pairs, size_t npairs, uint32_t cp,
                     uint32_t* value);
uint32_t H_str_simple_lower(uint32_t cp);
uint32_t H_str_simple_upper(uint32_t cp);
unsigned char H_str_combining_class(uint32_t cp);
size_t H_str_canonical_parts(uint32_t cp, uint32_t* out);
bool H_str_utf8_decode(const unsigned char* s, size_t len, size_t* used,
                       uint32_t* cp);
size_t H_str_utf8_encode(uint32_t cp, unsigned char* out);
bool H_str_is_whitespace(uint32_t cp);
int H_str_hex_value(unsigned char c);
bool H_str_is_unreserved(unsigned char c);
size_t H_str_html_write(unsigned char c, unsigned char* out);
size_t H_str_url_encode_write(unsigned char c, unsigned char* out);
int H_lua_str_require(lua_State* L, const char** text, size_t* len);
int H_lua_str_fail(lua_State* L, const char* err);
size_t H_str_fold_bytes(uint32_t cp, int depth, bool* ok);
size_t H_str_fold_write(uint32_t cp, unsigned char* out, size_t cap,
                        int depth, bool* ok);
int H_lua_str_case(lua_State* L, bool upper);
int H_lua_str_trim(lua_State* L);
int H_lua_str_lower_utf8(lua_State* L);
int H_lua_str_upper_utf8(lua_State* L);
int H_lua_str_fold_accents(lua_State* L);
int H_lua_str_html_escape(lua_State* L);
int H_lua_str_url_encode(lua_State* L);
int H_lua_str_url_decode(lua_State* L);

// ----------------------------------------------------------------------------
// scripting_api_crypto.c
// ----------------------------------------------------------------------------

#define H_LUA_CRYPTO_ERR_BAD_STRING "bad string"
#define H_LUA_CRYPTO_ERR_BAD_COUNT "bad count"
#define H_LUA_CRYPTO_ERR_BAD_BASE64 "bad base64"
#define H_LUA_CRYPTO_ERR_BAD_FLAG "bad flag"
#define H_LUA_CRYPTO_ERR_NOMEM "out of memory"
#define H_LUA_CRYPTO_ERR_RANDOM "random failed"
#define H_LUA_CRYPTO_MAX_RANDOM 4096

int H_lua_crypto_fail(lua_State* L, const char* err);
int H_lua_crypto_string_at(lua_State* L, int idx, const char** text,
                           size_t* len);
int H_lua_crypto_url_flag(lua_State* L, bool* url_safe);
int H_lua_crypto_count(lua_State* L, size_t* count);
void H_crypto_hex_write(const unsigned char* in, size_t n, char* out);
int H_lua_crypto_push_hex(lua_State* L, const unsigned char* in, size_t n);
int H_crypto_b64_value(unsigned char c, bool url_safe);
char* H_crypto_base64_encode(const unsigned char* data, size_t len,
                             bool url_safe, size_t* out_len);
const char* H_crypto_base64_decode(const unsigned char* in, size_t len,
                                   bool url_safe, unsigned char** out,
                                   size_t* out_len);
void H_crypto_uuid_format(const unsigned char* b, char* out);
int H_lua_crypto_sha256_hex(lua_State* L);
int H_lua_crypto_hmac_sha256_hex(lua_State* L);
int H_lua_crypto_random_hex(lua_State* L);
int H_lua_crypto_base64_encode(lua_State* L);
int H_lua_crypto_base64_decode(lua_State* L);
int H_lua_uuid_v4(lua_State* L);

// ----------------------------------------------------------------------------
// scripting_api_query.c
// ----------------------------------------------------------------------------

DatabaseQueue* resolve_db_queue(const char* db_name, char** err_out);
int H_lua_submit_query(lua_State* L,
                       const char* db_name,
                       const char* sql,
                       const char* params_json,
                       int timeout_seconds,
                       const char* call_label);
int get_default_query_timeout(void);
int H_lua_query(lua_State* L);
int H_lua_altquery(lua_State* L);
char* validate_jwt_and_get_db(const char* token, char** err_out);
int H_lua_authquery(lua_State* L);
struct scripting_claim_decision;
int scripting_query_claim_error(lua_State* L,
                                const struct scripting_claim_decision* decision);
jwt_validation_result_t scripting_authquery_take_jwt(const char* token,
                                                     char** err_out);
int H_lua_wait_one(lua_State* L, H_Handle* h);
int H_lua_wait(lua_State* L);
int H_lua_finish_sync_wait(lua_State* L, int n_pushed,
                           const char* alloc_err, const char* create_err);
int H_lua_query_sync(lua_State* L);
int H_lua_altquery_sync(lua_State* L);
int H_lua_authquery_sync(lua_State* L);

// ----------------------------------------------------------------------------
// scripting_api_mail_repo.c
// ----------------------------------------------------------------------------

typedef struct {
    MailRelayRepoStatus status;
    char error[256];
    json_t* data;
    int affected_rows;
} MailRepoLuaCtx;

void mail_repo_lua_callback(MailRelayRepoResult* result, void* user_data);
const char* mail_repo_status_message(MailRelayRepoStatus status, const char* detail);
int mail_repo_push_result(lua_State* L, MailRepoLuaCtx* ctx);
int H_lua_mail_template_list(lua_State* L);
int H_lua_mail_template_get(lua_State* L);
int H_lua_mail_route_list(lua_State* L);
int H_lua_mail_queue_get(lua_State* L);
int H_lua_mail_cleanup_queue(lua_State* L);
int H_lua_mail_cleanup_events(lua_State* L);
int H_lua_mail_cleanup_attempts(lua_State* L);
int H_lua_mail_cleanup_otp(lua_State* L);
int H_lua_mail_event_list_pending(lua_State* L);
int H_lua_mail_event_insert(lua_State* L);
void H_lua_install_mail_repo(lua_State* L);

// ----------------------------------------------------------------------------
// scripting_api_http.c
// ----------------------------------------------------------------------------

struct curl_slist* H_lua_headers_to_slist(lua_State* L, int idx);
int H_lua_opts_timeout(lua_State* L, int idx);
int H_lua_http_store_request(lua_State* L,
                             const char* method,
                             const char* url,
                             const char* body,
                             struct curl_slist* headers,
                             int timeout,
                             const char* content_type,
                             const char* err_prefix);
int H_lua_http_get(lua_State* L);
int H_lua_http_post(lua_State* L);
int H_lua_http_request(lua_State* L);
int H_lua_http_wait_one(lua_State* L, H_Handle* h);
int H_lua_http_push_inline_result(lua_State* L, OidcRpHttpResponse* resp, long elapsed_ms);
int H_lua_http_push_pool_result(lua_State* L, H_Handle* h);
int H_lua_http_get_sync(lua_State* L);
int H_lua_http_post_sync(lua_State* L);
int H_lua_http_request_sync(lua_State* L);

// ----------------------------------------------------------------------------
// scripting_api_llm.c
// ----------------------------------------------------------------------------

int H_lua_llm_call(lua_State* L);
int H_lua_llm_list(lua_State* L);
int H_lua_llm_wait_one(lua_State* L, H_Handle* h);
int H_lua_llm_call_sync(lua_State* L);
int H_lua_llm_list_sync(lua_State* L);

// ----------------------------------------------------------------------------
// scripting_api_mcp.c
// ----------------------------------------------------------------------------

typedef char* (*H_lua_mcp_list_rows_fn)(void);
typedef char* (*H_lua_mcp_fetch_source_fn)(const char* group, const char* name);
typedef char* (*H_lua_mcp_submit_job_fn)(const char* script_name,
                                         const char* source,
                                         const char* params_json);
typedef int (*H_lua_mcp_wait_job_fn)(lua_State* L, H_Handle* h);

extern H_lua_mcp_list_rows_fn H_lua_mcp_list_rows_hook;
extern H_lua_mcp_fetch_source_fn H_lua_mcp_fetch_source_hook;
extern H_lua_mcp_submit_job_fn H_lua_mcp_submit_job_hook;
extern H_lua_mcp_wait_job_fn H_lua_mcp_wait_job_hook;
extern int H_lua_mcp_submit_count;

void H_lua_mcp_clear_hooks(void);
char* H_lua_mcp_fetch_list_rows_json(void);
void H_lua_mcp_push_decoded_json_field(lua_State* L, json_t* row, const char* key);
void H_lua_mcp_push_row(lua_State* L, json_t* row);
char* H_lua_mcp_parent_hydrogen_json(lua_State* L);
char* H_lua_mcp_build_tool_params(lua_State* L, int args_idx, char** err_out);
char* H_lua_mcp_load_tool_source(const char* group, const char* script,
                                 char** options_out);
int H_lua_mcp_list(lua_State* L);
int H_lua_mcp_call(lua_State* L);
int H_lua_mcp_call_async(lua_State* L);
int H_lua_mcp_wait_one(lua_State* L, H_Handle* h);
int H_lua_mcp_capture_result_json(lua_State* L);
bool H_lua_mcp_copy_session_id(lua_State *L, char *dst, size_t dst_len);
int H_lua_mcp_elicit_url(lua_State *L);
int H_lua_mcp_upload_target(lua_State *L);
int H_lua_mcp_files_client(lua_State *L);

// ----------------------------------------------------------------------------
// scripting_api_time.c / scripting_api_time_zone.c
// LUA_SUPPORT Phase 4. H.time.
// ----------------------------------------------------------------------------

#define H_LUA_TIME_ERR_BAD_STRING "bad string"
#define H_LUA_TIME_ERR_BAD_ISO "bad iso"
#define H_LUA_TIME_ERR_BAD_EPOCH "bad epoch"
#define H_LUA_TIME_ERR_BAD_FORMAT "bad format"
#define H_LUA_TIME_ERR_BAD_TIMEZONE "bad timezone"
#define H_LUA_TIME_ERR_NOMEM "out of memory"
#define H_LUA_TIME_FORMAT_MAX 4096u
#define H_LUA_TIME_FORMAT_SRC_MAX 8192u
#define H_LUA_TIME_ZONE_NAME_MAX 64u

#define H_TIME_ZONE_BAD (-1)
#define H_TIME_ZONE_NOMEM (-2)
#define H_TIME_ZONE_FALLBACK 0
#define H_TIME_ZONE_FOUND 1

typedef struct HTimeSection {
    size_t data_off;
    size_t span;
    uint32_t timecnt;
    uint32_t typecnt;
    uint32_t charcnt;
    uint32_t leapcnt;
    uint32_t stdcnt;
    uint32_t utcnt;
} HTimeSection;

typedef struct HTimeRule {
    int kind;
    int a;
    int b;
    int c;
    int sec;
} HTimeRule;

int H_lua_time_fail(lua_State* L, const char* err);
int H_lua_time_epoch_at(lua_State* L, int idx, int64_t* epoch);
int H_lua_time_format_text(lua_State* L, int idx, const char** fmt, size_t* len);
bool H_time_is_leap(int year);
int H_time_days_in_month(int year, int month);
bool H_time_take_char(const char* text, size_t len, size_t* index, char expect);
bool H_time_take_digits(const char* text, size_t len, size_t* index,
                        int width, int* out);
bool H_time_parse_zone(const char* text, size_t len, size_t* index,
                       int* offset_east);
bool H_time_utc_from_fields(int year, int month, int day, int hour, int minute,
                            int second, int offset_east, int64_t* epoch);
bool H_time_parse_text(const char* text, size_t len, int64_t* epoch);
int H_lua_time_push_format(lua_State* L, int64_t epoch, long gmtoff, int isdst,
                           const char* zone, const char* fmt, size_t fmt_len);
int H_lua_time_parse_iso(lua_State* L);
int H_lua_time_format_utc(lua_State* L);
int H_lua_time_format_tz(lua_State* L);

void H_time_zone_set_utc(long* gmtoff, int* isdst, char* abbr, size_t abbr_cap);
bool H_time_name_ok(const char* name, size_t len);
bool H_time_path_inside(const char* resolved);
bool H_time_read_all(int fd, unsigned char* buf, size_t len);
int32_t H_time_be_i32(const unsigned char* p);
int64_t H_time_be_i64(const unsigned char* p);
bool H_time_copy_abbr(const unsigned char* chars, uint32_t charcnt,
                      uint32_t index, char* abbr, size_t abbr_cap);
bool H_time_section(const unsigned char* data, size_t len, size_t base,
                    int wide, HTimeSection* out);
bool H_time_posix_at(const unsigned char* data, size_t len, size_t pos,
                     int64_t epoch, long* gmtoff, int* isdst,
                     char* abbr, size_t abbr_cap);
int H_time_tzif_lookup(const unsigned char* data, size_t len, int64_t epoch,
                       long* gmtoff, int* isdst, char* abbr, size_t abbr_cap);
const char* H_time_posix_name(const char* p, const char* end,
                              char* out, size_t cap);
const char* H_time_posix_west(const char* p, const char* end, long* west);
const char* H_time_posix_int(const char* p, const char* end, int* out);
const char* H_time_posix_rule(const char* p, const char* end, HTimeRule* rule);
bool H_time_posix_rule_epoch(int year, const HTimeRule* rule, long gmtoff_east,
                             int64_t* out);
bool H_time_posix_offset(const char* tz, int64_t epoch, long* gmtoff, int* isdst,
                         char* abbr, size_t abbr_cap);
int H_time_zone_resolve(const char* name, size_t len, int64_t epoch,
                        long* gmtoff, int* isdst, char* abbr, size_t abbr_cap);

#ifdef __cplusplus
}
#endif

#endif /* HYDROGEN_SCRIPTING_SCRIPTING_API_INTERNAL_H */
