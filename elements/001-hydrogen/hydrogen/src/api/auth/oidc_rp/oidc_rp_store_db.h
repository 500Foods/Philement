/*
 * Shared OIDC RP state and handoff stores.
 *
 * StoreBackend "memory" (the default) keeps the in-process tables.
 * StoreBackend "database" hashes the key, seals the payload with HOD1,
 * and consumes a row with one statement. A database failure is
 * unavailable. It never falls back to memory.
 *
 * Take status is thread-local so /handoff and /callback can tell a miss
 * (401 / state_invalid) from a store outage (503 / server_error).
 */

#ifndef OIDC_RP_STORE_DB_H
#define OIDC_RP_STORE_DB_H

#include <stdbool.h>
#include <stddef.h>
#include <time.h>

#include <jansson.h>

#include "oidc_rp_handoff_store.h"
#include "oidc_rp_state.h"

typedef struct QueryResult QueryResult;

#define OIDC_RP_QREF_STATE_INSERT 192
#define OIDC_RP_QREF_STATE_CONSUME 193
#define OIDC_RP_QREF_STATE_SWEEP 194
#define OIDC_RP_QREF_HANDOFF_INSERT 195
#define OIDC_RP_QREF_HANDOFF_CONSUME 196
#define OIDC_RP_QREF_HANDOFF_SWEEP 197

#define OIDC_RP_STATE_TTL_DEFAULT 600
#define OIDC_RP_HANDOFF_TTL_DEFAULT 60

typedef enum OidcRpStoreKind {
    OIDC_RP_STORE_KIND_STATE = 0,
    OIDC_RP_STORE_KIND_HANDOFF = 1
} OidcRpStoreKind;

typedef enum OidcRpStoreStatus {
    OIDC_RP_STORE_OK = 0,
    OIDC_RP_STORE_MISS = 1,
    OIDC_RP_STORE_UNAVAILABLE = 2
} OidcRpStoreStatus;

void oidc_rp_store_note(OidcRpStoreKind kind, OidcRpStoreStatus status);
OidcRpStoreStatus oidc_rp_store_status(OidcRpStoreKind kind);
bool oidc_rp_store_is_database(void);

bool oidc_rp_store_sha256_hex(const char *text, char out[65]);
json_t *oidc_rp_store_query_params(const char *hash_name,
                                   const char *hash,
                                   const char *provider,
                                   const char *payload,
                                   int ttl_seconds,
                                   bool with_ttl);
json_t *oidc_rp_json_get_ci(json_t *obj, const char *key);

bool oidc_rp_store_db_put_state(const char *state,
                                const char *nonce,
                                const char *code_verifier,
                                const char *database,
                                const char *return_to,
                                const char *client_ip,
                                const char *provider_name,
                                int ttl_seconds);
OidcRpStateRecord *oidc_rp_store_db_take_state(const char *state);

bool oidc_rp_store_db_put_handoff(const char *handoff,
                                  const char *jwt,
                                  int account_id,
                                  const char *username,
                                  const char *roles,
                                  const char *client_ip,
                                  time_t expires_at,
                                  int ttl_seconds);
OidcRpHandoffRecord *oidc_rp_store_db_take_handoff(const char *handoff);

const char *oidc_rp_store_purpose(OidcRpStoreKind kind);
const char *oidc_rp_store_hash_name(OidcRpStoreKind kind);
int oidc_rp_store_insert_ref(OidcRpStoreKind kind);
int oidc_rp_store_consume_ref(OidcRpStoreKind kind);
int oidc_rp_store_sweep_ref(OidcRpStoreKind kind);
bool oidc_rp_store_db_ready(void);
QueryResult *oidc_rp_store_db_exec(int query_ref, json_t *params);
void oidc_rp_store_db_sweep(OidcRpStoreKind kind);
bool oidc_rp_store_db_insert(OidcRpStoreKind kind,
                             const char *hash_hex,
                             const char *provider,
                             const char *payload_b64,
                             int ttl_seconds);
char *oidc_rp_store_seal_b64(OidcRpStoreKind kind,
                             const char *provider,
                             const char *hash_hex,
                             json_t *payload);
char *oidc_rp_store_open_b64(OidcRpStoreKind kind,
                             const char *provider,
                             const char *hash_hex,
                             const char *payload_b64);
char *oidc_rp_store_payload_text(const QueryResult *result);
json_t *oidc_rp_store_db_consume_json(OidcRpStoreKind kind, const char *primary);
OidcRpStateRecord *oidc_rp_store_state_from_json(const char *state, json_t *obj);
OidcRpHandoffRecord *oidc_rp_store_handoff_from_json(const char *handoff, json_t *obj);

#endif /* OIDC_RP_STORE_DB_H */
