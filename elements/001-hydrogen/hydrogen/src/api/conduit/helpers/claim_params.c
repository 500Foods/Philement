/*
 * Claim-parameter enforcement for authenticated Conduit queries.
 *
 * Mapped parameters are integers. A missing required name is 400.
 * A present parameter that fails a rule is 403. Logs name the account
 * and the parameter, never the supplied or claimed value.
 */

#include <src/hydrogen.h>

#include <limits.h>
#include <stdio.h>
#include <string.h>

#include <jansson.h>
#include <microhttpd.h>

#include <src/api/api_utils.h>
#include <src/api/auth/auth_service.h>
#include <src/config/config_databases.h>
#include <src/database/database_params.h>
#include <src/logging/logging.h>

#if defined(USE_MOCK_API_UTILS)
#include <unity/mocks/mock_api_utils.h>
#endif

#include "claim_params.h"

void conduit_claim_log(const char *kind, int query_ref, int user_id, const char *name) {
    if (!kind) {
        kind = CONDUIT_CLAIM_MISMATCH_ERROR;
    }
    if (!name) {
        name = "";
    }
    log_this(SR_AUTH, "%s: query_ref=%d user_id=%d parameter=%s",
             LOG_LEVEL_ALERT, 4, kind, query_ref, user_id, name);
}

bool conduit_claim_is_required(const DatabaseConnection *conn, const char *name) {
    int i;
    int limit;

    if (!conn || !name) {
        return false;
    }
    limit = conn->required_auth_param_count;
    if (limit > MAX_CLAIM_PARAMS) {
        limit = MAX_CLAIM_PARAMS;
    }
    for (i = 0; i < limit; i++) {
        if (conn->required_auth_params[i] &&
            strcmp(conn->required_auth_params[i], name) == 0) {
            return true;
        }
    }
    return false;
}

const char *conduit_claim_first_required(const DatabaseConnection *conn) {
    int i;
    int limit;

    if (!conn) {
        return NULL;
    }
    limit = conn->required_auth_param_count;
    if (limit > MAX_CLAIM_PARAMS) {
        limit = MAX_CLAIM_PARAMS;
    }
    for (i = 0; i < limit; i++) {
        if (conn->required_auth_params[i]) {
            return conn->required_auth_params[i];
        }
    }
    return NULL;
}

size_t conduit_claim_count_name(const ParameterList *params, const char *name,
                                const TypedParameter **match) {
    size_t i;
    size_t count = 0;

    if (match) {
        *match = NULL;
    }
    if (!params || !name) {
        return 0;
    }
    if (params->count > 0 && !params->params) {
        return 2;
    }
    for (i = 0; i < params->count; i++) {
        const TypedParameter *param = params->params[i];
        if (!param || !param->name) {
            continue;
        }
        if (strcmp(param->name, name) == 0) {
            count++;
            if (count == 1 && match) {
                *match = param;
            }
        }
    }
    return count;
}

bool conduit_claim_json_integer(const jwt_claims_t *claims, const char *path,
                                long long *out) {
    const char *key;
    json_t *value;

    if (!claims || !path || !out) {
        return false;
    }
    if (strcmp(path, "user_id") == 0) {
        *out = (long long)claims->user_id;
        return true;
    }
    if (strncmp(path, "session.", 8) != 0 || path[8] == '\0') {
        return false;
    }
    key = path + 8;
    if (!claims->session) {
        return false;
    }
    value = json_object_get(claims->session, key);
    if (!value || !json_is_integer(value)) {
        return false;
    }
    *out = (long long)json_integer_value(value);
    return true;
}

int conduit_claim_item_query_ref(json_t *query_obj) {
    json_t *ref;
    json_int_t value;

    if (!json_is_object(query_obj)) {
        return 0;
    }
    ref = json_object_get(query_obj, "query_ref");
    if (!ref || !json_is_integer(ref)) {
        return 0;
    }
    value = json_integer_value(ref);
    if (value > INT_MAX || value < INT_MIN) {
        return 0;
    }
    return (int)value;
}

ParameterList *conduit_claim_params_from_item(json_t *query_obj, bool *parse_failed) {
    json_t *params;
    char *dump;
    ParameterList *list;

    if (parse_failed) {
        *parse_failed = false;
    }
    if (!json_is_object(query_obj)) {
        if (parse_failed) {
            *parse_failed = true;
        }
        return NULL;
    }
    params = json_object_get(query_obj, "params");
    if (!params || json_is_null(params)) {
        list = calloc(1, sizeof(*list));
        if (!list && parse_failed) {
            *parse_failed = true;
        }
        return list;
    }
    if (!json_is_object(params)) {
        if (parse_failed) {
            *parse_failed = true;
        }
        return NULL;
    }
    dump = json_dumps(params, JSON_COMPACT);
    if (!dump) {
        if (parse_failed) {
            *parse_failed = true;
        }
        return NULL;
    }
    list = parse_typed_parameters(dump, SR_AUTH);
    free(dump);
    if (!list && parse_failed) {
        *parse_failed = true;
    }
    return list;
}

json_t *conduit_claim_item_json(json_t *query_obj, conduit_claim_status_t status,
                                const char *failed_name, bool not_executed) {
    json_t *item;

    item = json_object();
    if (!item) {
        return NULL;
    }
    json_object_set_new(item, "success", json_false());
    if (json_is_object(query_obj)) {
        json_t *ref = json_object_get(query_obj, "query_ref");
        if (ref && json_is_integer(ref)) {
            json_object_set_new(item, "query_ref", json_integer(json_integer_value(ref)));
        }
    }
    if (not_executed) {
        json_object_set_new(item, "error", json_string(CONDUIT_CLAIM_BATCH_SKIPPED_ERROR));
        return item;
    }
    if (status == CONDUIT_CLAIM_MISSING) {
        char message[160];
        snprintf(message, sizeof(message), "%s%s",
                 CONDUIT_CLAIM_MISSING_PREFIX, failed_name ? failed_name : "");
        json_object_set_new(item, "error", json_string(message));
        json_object_set_new(item, "code", json_string(CONDUIT_CLAIM_MISSING_CODE));
        return item;
    }
    json_object_set_new(item, "error", json_string(CONDUIT_CLAIM_MISMATCH_ERROR));
    json_object_set_new(item, "code", json_string(CONDUIT_CLAIM_MISMATCH_CODE));
    return item;
}

conduit_claim_result_t conduit_enforce_claim_params(const DatabaseConnection *conn,
                                                    const jwt_claims_t *claims,
                                                    const ParameterList *params,
                                                    int query_ref) {
    conduit_claim_result_t out;
    int account;
    int limit;
    int i;
    const char *first_mismatch = NULL;
    const char *first_missing = NULL;

    memset(&out, 0, sizeof(out));
    out.status = CONDUIT_CLAIM_OK;
    if (!conn || conn->claim_param_count <= 0) {
        return out;
    }

    account = claims ? claims->user_id : 0;
    if (!claims || !claims->database || !conn->connection_name ||
        strcmp(claims->database, conn->connection_name) != 0) {
        conduit_claim_log(CONDUIT_CLAIM_MISMATCH_ERROR, query_ref, account, "(database)");
        out.status = CONDUIT_CLAIM_MISMATCH;
        out.failed_name = "(database)";
        return out;
    }

    limit = conn->claim_param_count;
    if (limit > MAX_CLAIM_PARAMS) {
        limit = MAX_CLAIM_PARAMS;
    }
    for (i = 0; i < limit; i++) {
        const char *name = conn->claim_params[i].name;
        const char *path = conn->claim_params[i].path;
        const TypedParameter *match = NULL;
        size_t count;
        bool required;
        bool mismatch = false;
        long long claim_value = 0;

        if (!name || !path) {
            continue;
        }
        count = conduit_claim_count_name(params, name, &match);
        required = conduit_claim_is_required(conn, name);
        if (count == 0) {
            if (required) {
                if (!first_missing) {
                    first_missing = name;
                }
                conduit_claim_log(CONDUIT_CLAIM_MISSING_LOG, query_ref, account, name);
            }
            continue;
        }
        if (count != 1 || !match || match->is_null || match->type != PARAM_TYPE_INTEGER) {
            mismatch = true;
        } else if (!conduit_claim_json_integer(claims, path, &claim_value) ||
                   claim_value == 0 || claim_value != match->value.int_value) {
            mismatch = true;
        }
        if (mismatch) {
            if (!first_mismatch) {
                first_mismatch = name;
            }
            conduit_claim_log(CONDUIT_CLAIM_MISMATCH_ERROR, query_ref, account, name);
        }
    }

    if (first_mismatch) {
        out.status = CONDUIT_CLAIM_MISMATCH;
        out.failed_name = first_mismatch;
    } else if (first_missing) {
        out.status = CONDUIT_CLAIM_MISSING;
        out.failed_name = first_missing;
    }
    return out;
}

json_t *conduit_claim_append_item(json_t *results, json_t *query_obj,
                                         conduit_claim_status_t status,
                                         const char *failed_name, bool not_executed) {
    json_t *item = conduit_claim_item_json(query_obj, status, failed_name, not_executed);
    if (!item) {
        return NULL;
    }
    if (json_array_append_new(results, item) != 0) {
        return NULL;
    }
    return results;
}

conduit_claim_batch_t conduit_claim_batch_check(const DatabaseConnection *conn,
                                                const jwt_claims_t *claims,
                                                json_t *queries) {
    conduit_claim_batch_t out;
    size_t n;
    size_t i;
    bool cross;
    int account;
    bool any_mismatch = false;
    json_t *results = NULL;

    memset(&out, 0, sizeof(out));
    out.kind = CONDUIT_CLAIM_BATCH_PROCEED;
    out.http_status = MHD_HTTP_OK;

    if (!conn || conn->claim_param_count <= 0) {
        return out;
    }
    if (!json_is_array(queries)) {
        out.kind = CONDUIT_CLAIM_BATCH_ERROR;
        out.http_status = MHD_HTTP_INTERNAL_SERVER_ERROR;
        return out;
    }
    n = json_array_size(queries);
    if (n == 0) {
        return out;
    }

    account = claims ? claims->user_id : 0;
    cross = !claims || !claims->database || !conn->connection_name ||
        strcmp(claims->database, conn->connection_name) != 0;
    if (cross) {
        conduit_claim_log(CONDUIT_CLAIM_MISMATCH_ERROR,
                          conduit_claim_item_query_ref(json_array_get(queries, 0)),
                          account, "(database)");
        results = json_array();
        if (!results) {
            out.kind = CONDUIT_CLAIM_BATCH_ERROR;
            out.http_status = MHD_HTTP_INTERNAL_SERVER_ERROR;
            return out;
        }
        for (i = 0; i < n; i++) {
            if (!conduit_claim_append_item(results, json_array_get(queries, i),
                                           CONDUIT_CLAIM_MISMATCH, NULL, false)) {
                json_decref(results);
                out.kind = CONDUIT_CLAIM_BATCH_ERROR;
                out.http_status = MHD_HTTP_INTERNAL_SERVER_ERROR;
                return out;
            }
        }
        out.kind = CONDUIT_CLAIM_BATCH_REFUSE;
        out.http_status = MHD_HTTP_FORBIDDEN;
        out.results = results;
        return out;
    }

    {
        typedef struct ClaimOutcome {
            conduit_claim_status_t status;
            const char *name;
        } ClaimOutcome;
        ClaimOutcome *outcomes = calloc(n, sizeof(*outcomes));
        bool any_missing = false;
        if (!outcomes) {
            out.kind = CONDUIT_CLAIM_BATCH_ERROR;
            out.http_status = MHD_HTTP_INTERNAL_SERVER_ERROR;
            return out;
        }

        for (i = 0; i < n; i++) {
            json_t *query = json_array_get(queries, i);
            int query_ref = conduit_claim_item_query_ref(query);
            bool parse_failed = false;
            ParameterList *list;
            conduit_claim_result_t one;

            if (!json_is_object(query)) {
                const char *required_name = conduit_claim_first_required(conn);
                if (required_name) {
                    outcomes[i].status = CONDUIT_CLAIM_MISSING;
                    outcomes[i].name = required_name;
                    any_missing = true;
                    conduit_claim_log(CONDUIT_CLAIM_MISSING_LOG, query_ref, account, required_name);
                }
                continue;
            }
            list = conduit_claim_params_from_item(query, &parse_failed);
            if (parse_failed || !list) {
                outcomes[i].status = CONDUIT_CLAIM_MISMATCH;
                outcomes[i].name = "(params)";
                any_mismatch = true;
                conduit_claim_log(CONDUIT_CLAIM_MISMATCH_ERROR, query_ref, account, "(params)");
                free_parameter_list(list);
                continue;
            }
            one = conduit_enforce_claim_params(conn, claims, list, query_ref);
            free_parameter_list(list);
            outcomes[i].status = one.status;
            outcomes[i].name = one.failed_name;
            if (one.status == CONDUIT_CLAIM_MISMATCH) {
                any_mismatch = true;
            } else if (one.status == CONDUIT_CLAIM_MISSING) {
                any_missing = true;
            }
        }

        if (!any_mismatch && !any_missing) {
            free(outcomes);
            return out;
        }

        results = json_array();
        if (!results) {
            free(outcomes);
            out.kind = CONDUIT_CLAIM_BATCH_ERROR;
            out.http_status = MHD_HTTP_INTERNAL_SERVER_ERROR;
            return out;
        }
        for (i = 0; i < n; i++) {
            bool skipped = outcomes[i].status == CONDUIT_CLAIM_OK;
            if (!conduit_claim_append_item(results, json_array_get(queries, i),
                                           outcomes[i].status, outcomes[i].name, skipped)) {
                json_decref(results);
                free(outcomes);
                out.kind = CONDUIT_CLAIM_BATCH_ERROR;
                out.http_status = MHD_HTTP_INTERNAL_SERVER_ERROR;
                return out;
            }
        }
        free(outcomes);
    }

    out.kind = CONDUIT_CLAIM_BATCH_REFUSE;
    out.http_status = any_mismatch ? MHD_HTTP_FORBIDDEN : MHD_HTTP_BAD_REQUEST;
    out.results = results;
    return out;
}

enum MHD_Result conduit_send_claim_failure(struct MHD_Connection *connection,
                                           const conduit_claim_result_t *claim) {
    json_t *body;
    unsigned int status;

    if (!connection || !claim || claim->status == CONDUIT_CLAIM_OK) {
        return MHD_NO;
    }
    body = json_object();
    if (!body) {
        return MHD_NO;
    }
    if (claim->status == CONDUIT_CLAIM_MISSING) {
        char message[160];
        snprintf(message, sizeof(message), "%s%s",
                 CONDUIT_CLAIM_MISSING_PREFIX, claim->failed_name ? claim->failed_name : "");
        json_object_set_new(body, "error", json_string(message));
        json_object_set_new(body, "code", json_string(CONDUIT_CLAIM_MISSING_CODE));
        status = MHD_HTTP_BAD_REQUEST;
    } else {
        json_object_set_new(body, "error", json_string(CONDUIT_CLAIM_MISMATCH_ERROR));
        json_object_set_new(body, "code", json_string(CONDUIT_CLAIM_MISMATCH_CODE));
        status = MHD_HTTP_FORBIDDEN;
    }
    return api_send_json_response(connection, body, status);
}

bool conduit_reject_claim_batch(struct MHD_Connection *connection,
                                const char *database,
                                const jwt_claims_t *claims,
                                json_t *queries,
                                enum MHD_Result *sent) {
    const DatabaseConnection *conn = NULL;
    conduit_claim_batch_t batch;
    json_t *response;

    if (app_config && database) {
        conn = find_database_connection(&app_config->databases, database);
    }
    batch = conduit_claim_batch_check(conn, claims, queries);
    if (batch.kind == CONDUIT_CLAIM_BATCH_PROCEED) {
        return false;
    }
    if (batch.kind != CONDUIT_CLAIM_BATCH_REFUSE || !batch.results) {
        json_decref(batch.results);
        response = json_object();
        if (!response) {
            if (sent) {
                *sent = MHD_NO;
            }
            return true;
        }
        json_object_set_new(response, "success", json_false());
        json_object_set_new(response, "error", json_string("Internal server error"));
        if (sent) {
            *sent = api_send_json_response(connection, response, MHD_HTTP_INTERNAL_SERVER_ERROR);
        } else {
            json_decref(response);
        }
        return true;
    }

    response = json_object();
    if (!response) {
        json_decref(batch.results);
        if (sent) {
            *sent = MHD_NO;
        }
        return true;
    }
    json_object_set_new(response, "success", json_false());
    json_object_set_new(response, "results", batch.results);
    json_object_set_new(response, "database", json_string(database ? database : ""));
    json_object_set_new(response, "total_execution_time_ms", json_integer(0));
    if (sent) {
        *sent = api_send_json_response(connection, response, batch.http_status);
    } else {
        json_decref(response);
    }
    return true;
}
