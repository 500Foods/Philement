/*
 * Claim-parameter enforcement for authenticated Conduit queries.
 *
 * v1 compares mapped parameters as integers. The helper does not send
 * HTTP. Callers send 400 or 403 from the result.
 */

#ifndef CONDUIT_CLAIM_PARAMS_H
#define CONDUIT_CLAIM_PARAMS_H

#include <stdbool.h>
#include <stddef.h>

#include <jansson.h>
#include <microhttpd.h>

#include <src/api/auth/auth_service.h>
#include <src/config/config_databases.h>
#include <src/database/database_params.h>

#define CONDUIT_CLAIM_MISMATCH_ERROR "Authenticated parameter mismatch"
#define CONDUIT_CLAIM_MISMATCH_CODE "auth_param_mismatch"
#define CONDUIT_CLAIM_MISSING_CODE "missing_auth_param"
#define CONDUIT_CLAIM_MISSING_LOG "Missing required authenticated parameter"
#define CONDUIT_CLAIM_MISSING_PREFIX "Missing required authenticated parameter: "
/* A batch item that passed the check while a sibling failed. The plan
 * names no code for that item. */
#define CONDUIT_CLAIM_BATCH_SKIPPED_ERROR "Batch not executed"

typedef enum {
    CONDUIT_CLAIM_OK = 0,
    CONDUIT_CLAIM_MISSING,
    CONDUIT_CLAIM_MISMATCH
} conduit_claim_status_t;

typedef struct {
    conduit_claim_status_t status;
    const char *failed_name;
} conduit_claim_result_t;

typedef enum {
    CONDUIT_CLAIM_BATCH_PROCEED = 0,
    CONDUIT_CLAIM_BATCH_REFUSE,
    CONDUIT_CLAIM_BATCH_ERROR
} conduit_claim_batch_kind_t;

typedef struct {
    conduit_claim_batch_kind_t kind;
    unsigned int http_status;
    json_t *results;
} conduit_claim_batch_t;

void conduit_claim_log(const char *kind, int query_ref, int user_id, const char *name);

bool conduit_claim_is_required(const DatabaseConnection *conn, const char *name);

const char *conduit_claim_first_required(const DatabaseConnection *conn);

size_t conduit_claim_count_name(const ParameterList *params, const char *name,
                                const TypedParameter **match);

bool conduit_claim_json_integer(const jwt_claims_t *claims, const char *path,
                                long long *out);

int conduit_claim_item_query_ref(json_t *query_obj);

ParameterList *conduit_claim_params_from_item(json_t *query_obj, bool *parse_failed);

json_t *conduit_claim_item_json(json_t *query_obj, conduit_claim_status_t status,
                                const char *failed_name, bool not_executed);

/* Appends one item. json_array_append_new releases the item on failure. */
json_t *conduit_claim_append_item(json_t *results, json_t *query_obj,
                                  conduit_claim_status_t status,
                                  const char *failed_name, bool not_executed);

/*
 * Feature off (NULL connection or claim_param_count <= 0) is OK.
 * A database name that differs from the token is a mismatch.
 * failed_name points at config storage or a string literal.
 */
conduit_claim_result_t conduit_enforce_claim_params(const DatabaseConnection *conn,
                                                    const jwt_claims_t *claims,
                                                    const ParameterList *params,
                                                    int query_ref);

/*
 * NULL results and PROCEED when every item may run, including when the
 * feature is off. REFUSE carries one result per request item. The caller
 * frees results. ERROR means do not execute.
 */
conduit_claim_batch_t conduit_claim_batch_check(const DatabaseConnection *conn,
                                                const jwt_claims_t *claims,
                                                json_t *queries);

enum MHD_Result conduit_send_claim_failure(struct MHD_Connection *connection,
                                           const conduit_claim_result_t *claim);

/*
 * Looks up the target connection. Returns true when a response was sent
 * and the caller must not execute. *sent is the queue result.
 */
bool conduit_reject_claim_batch(struct MHD_Connection *connection,
                                const char *database,
                                const jwt_claims_t *claims,
                                json_t *queries,
                                enum MHD_Result *sent);

#endif /* CONDUIT_CLAIM_PARAMS_H */
