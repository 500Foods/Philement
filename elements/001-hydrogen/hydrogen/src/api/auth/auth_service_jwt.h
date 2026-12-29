/*
 * Auth Service JWT Functions Header
 *
 * Internal header for JWT-related operations
 */

#ifndef HYDROGEN_AUTH_SERVICE_JWT_H
#define HYDROGEN_AUTH_SERVICE_JWT_H

#include <stdbool.h>
#include <stdlib.h>
#include <time.h>
#include "auth_service.h"

// JWT utility functions (Base64url is now in utils_crypto.h)
char* generate_jti(void);
char* compute_token_hash(const char* token);
char* compute_password_hash(const char* password, int account_id);

// JWT configuration
jwt_config_t* get_jwt_config(void);
void free_jwt_config(jwt_config_t* config);

// JWT generation and validation
char* generate_jwt(account_info_t* account, system_info_t* system,
                   const char* client_ip, const char* tz, const char* database, time_t issued_at);
char* generate_jwt_with_oidc(account_info_t* account, system_info_t* system,
                               const char* client_ip, const char* tz, const char* database,
                               time_t issued_at, const char* id_token, const char* idp_provider);
char* generate_new_jwt(jwt_claims_t* old_claims);

/* Session claims at mint time. OFF leaves the payload unchanged.
 * READY stores an owned object in *out. FAILED refuses the token. */
typedef enum {
    JWT_SESSION_OFF = 0,
    JWT_SESSION_READY = 1,
    JWT_SESSION_FAILED = 2
} jwt_session_status_t;

jwt_session_status_t jwt_session_fail(int account_id, const char* database,
                                      int query_ref, const char* reason);
json_t* jwt_session_parse_cell(json_t* cell);
json_t* jwt_session_object_from_result(QueryResult* result, const char** reason);
jwt_session_status_t jwt_session_load(int account_id, const char* database, json_t** out);
char* jwt_payload_attach_session(char* payload_json, json_t* session);
bool jwt_payload_apply_session(char** payload_json, int account_id, const char* database);

jwt_validation_result_t validate_jwt(const char* token, const char* database);
char* generate_new_jwt(jwt_claims_t* old_claims);

/* Issued-at kept across renewal. A missing original falls back to now. */
time_t jwt_renewal_issued_at(time_t original_iat, time_t now);

// JWT validation wrappers
jwt_validation_result_t validate_jwt_token(const char* token, const char* database);
jwt_validation_result_t validate_jwt_for_logout(const char* token, const char* database);

// Memory cleanup
void free_jwt_claims(jwt_claims_t* claims);
void free_jwt_validation_result(jwt_validation_result_t* result);

#endif /* HYDROGEN_AUTH_SERVICE_JWT_H */
