/*
 * Personal access tokens.
 *
 * A token carries a role ceiling chosen from the roles the account held
 * when it was issued. Exchange, MCP, and renew keep only the intersection
 * with the roles the account still holds.
 *
 * GET/POST /api/auth/tokens and POST /api/auth/tokens/revoke require a JWT.
 * POST /api/auth/token exchanges the secret for a one-hour JWT.
 */

#ifndef HYDROGEN_AUTH_TOKENS_H
#define HYDROGEN_AUTH_TOKENS_H

#include <microhttpd.h>
#include <stdbool.h>
#include <stddef.h>
#include <jansson.h>

#include <src/api/auth/auth_service.h>

#define ACCESS_TOKEN_BODY_LEN 43
#define ACCESS_TOKEN_HINT_LEN 5
#define ACCESS_TOKEN_ROLE_MAX 64
#define ACCESS_TOKEN_CAP 20

#define ACCESS_TOKEN_Q_LIST 175
#define ACCESS_TOKEN_Q_INSERT 176
#define ACCESS_TOKEN_Q_REVOKE 177
#define ACCESS_TOKEN_Q_LOOKUP 178
#define ACCESS_TOKEN_Q_TOUCH 179
#define ACCESS_TOKEN_Q_SESSION 180

/** Seconds for 1d, 30d, or 1y. Zero when the lifetime is not one of those. */
int access_token_lifetime_seconds(const char *lifetime);

/** 1 to 64 characters. Letters, digits, spaces, and ._- . Not only spaces. */
bool access_token_name_ok(const char *name);

/** 1 to 64 characters from [A-Za-z0-9_-]. This is the database name inside the secret. */
bool access_token_database_ok(const char *database);

/**
 * A timezone safe to pass to the JWT, or "UTC".
 * The returned pointer is tz itself or a string literal.
 */
const char *access_token_timezone(const char *tz);

/** 43-character base64url body. */
bool access_token_body_ok(const char *body);

/** pat_<database>_<body>. The caller frees the result. NULL when either part is rejected. */
char *access_token_format(const char *database, const char *body);

/**
 * Copies the database out of a secret.
 * The body is the last ACCESS_TOKEN_BODY_LEN characters.
 */
bool access_token_split(const char *secret, char *database, size_t database_cap);

/** First ACCESS_TOKEN_HINT_LEN characters of the random body. */
bool access_token_hint(const char *body, char *out, size_t out_cap);

/**
 * Parse a comma-separated list of positive role ids.
 * 1 and *count 0 when csv is empty. 0 when a token is not a positive integer
 * or the list is longer than cap.
 */
int access_token_parse_roles(const char *csv, int *ids, size_t cap, size_t *count);

/** Sort ascending and drop duplicates. */
void access_token_sort_roles(int *ids, size_t *count);

/**
 * Canonical ceiling for the requested ids.
 * 1 and a heap string the caller frees. The string is at most 250 characters.
 * 0 when the request is empty, names a role held does not contain, or
 * does not fit the column. -1 on allocation failure.
 */
int access_token_ceiling(const int *requested, size_t count, const char *held, char **out);

/**
 * Roles present in both lists, ascending, comma-separated.
 * Empty string when the overlap is empty or a list cannot be parsed.
 * NULL only on allocation failure. The caller frees the result.
 */
char *access_token_intersect_roles(const char *ceiling, const char *held);

/** Column, or the same name in upper case. The pointer belongs to row. */
json_t *access_token_field(json_t *row, const char *name);

/** Integer column, or fallback when the column is missing. */
int access_token_field_int(json_t *row, const char *name, int fallback);

/** Heap copy of a string column. An integer column is rendered in decimal. NULL when missing. */
char *access_token_field_text(json_t *row, const char *name);

typedef struct AccessTokenGrant {
    int token_id;
    int account_id;
    int system_id;
    int app_id;
    char *username;
    char *roles;
    char database[65];
} AccessTokenGrant;

void access_token_grant_clear(AccessTokenGrant *grant);

/**
 * Load a live grant and keep the roles the account still holds.
 * 1 fills grant. 0 the secret is not a live grant with roles left.
 * -1 the database call failed. client_ip may be NULL.
 */
int access_token_load(const char *secret, const char *client_ip, AccessTokenGrant *grant);

/** Active tokens for the account. 1 and a JSON array the caller frees. -1 on failure. */
int access_token_list(const char *database, int account_id, json_t **out);

/**
 * Roles the account holds now, plus [{id, name}, ...] for the form.
 * 1 on success. held is "" when the account has none. -1 on failure.
 */
int access_token_held_roles(const char *database, int account_id, char **held, json_t **named);

/**
 * Store one grant. The secret is hashed here and is not written to the log.
 * 1 stored. 0 the database rejected the row. -1 the call failed.
 */
int access_token_insert(const char *database, int account_id, int system_id, int app_id,
                         const char *name, const char *hint, const char *secret,
                         const char *roles, int lifetime_seconds);

/** 1 revoked. 0 no active row. -1 the call failed. */
int access_token_revoke(const char *database, int account_id, int token_id);

/** A detached copy of a JSON value, or null when the value is missing. */
json_t *access_token_copy_value(json_t *value);

/** JSON array of rows, an empty array when the query returned none, or NULL on failure. */
json_t *access_token_rows(QueryResult *result);

/** Owns strings and integers. NULL when the wrapper cannot be built. */
json_t *access_token_params(json_t *strings, json_t *integers);

/** Best-effort last-use stamp. Failures are logged and ignored. */
void access_token_touch(const char *database, int token_id, int account_id, const char *client_ip);

/**
 * Build pat_<database>_<43 chars> and the 5-character hint.
 * The caller wipes and frees the secret. NULL when random bytes are unavailable.
 */
char *access_token_issue_secret(const char *database, char *hint, size_t hint_cap);

/**
 * Resolve a secret in its own database.
 * 1 fills sub, roles, and database (caller frees each).
 * 0 the secret is not a live grant. -1 the database call failed.
 * client_ip may be NULL. A live grant records last use.
 */
int access_token_accept_ex(const char *secret, const char *client_ip,
                            char **sub, char **roles, char **database,
                            int *token_id_out);

/* Callers that do not need the PAT id. token_id_out is NULL. */
#define access_token_accept(secret, client_ip, sub, roles, database) \
    access_token_accept_ex((secret), (client_ip), (sub), (roles), (database), NULL)

/**
 * When claims->pat_id is set, replace claims->roles with the live intersection.
 * 1 when the session may continue (including a login JWT, which is left alone).
 * 0 when the grant is gone, expired, revoked, or has no roles left.
 * -1 when the database call failed.
 */
int access_token_refresh_roles(jwt_claims_t *claims);

json_t *access_token_error(const char *code, const char *message);

void access_token_release(jwt_validation_result_t *jwt_result, json_t *request);

enum MHD_Result access_token_send(struct MHD_Connection *connection,
                                  jwt_validation_result_t *jwt_result,
                                  json_t *request, json_t *body, unsigned int status);

int access_token_session(jwt_validation_result_t *jwt_result, int *account_id,
                          const char **database, int *system_id, int *app_id);

int access_token_requested_roles(json_t *request, int *ids, size_t cap, size_t *count);

bool access_token_name_taken(json_t *rows, const char *name);

enum MHD_Result access_token_list_response(struct MHD_Connection *connection,
                                           jwt_validation_result_t *jwt_result);

enum MHD_Result access_token_create(struct MHD_Connection *connection,
                                    jwt_validation_result_t *jwt_result, json_t *request);

enum MHD_Result handle_auth_tokens(
    struct MHD_Connection *connection,
    const char *url,
    const char *method,
    const char *version,
    const char *upload_data,
    size_t *upload_data_size,
    void **con_cls
);

enum MHD_Result handle_auth_tokens_revoke(
    struct MHD_Connection *connection,
    const char *url,
    const char *method,
    const char *version,
    const char *upload_data,
    size_t *upload_data_size,
    void **con_cls
);

enum MHD_Result handle_auth_token_exchange(
    struct MHD_Connection *connection,
    const char *url,
    const char *method,
    const char *version,
    const char *upload_data,
    size_t *upload_data_size,
    void **con_cls
);

#endif /* HYDROGEN_AUTH_TOKENS_H */
