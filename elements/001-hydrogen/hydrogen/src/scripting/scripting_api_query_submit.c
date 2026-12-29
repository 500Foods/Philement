/*
 * Scripting Subsystem - Host API: H.query, H.altquery, H.authquery
 *
 * Phase 13 of the LUA_PLAN: conduit-equivalent async query functions.
 */

#include <src/hydrogen.h>

#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <math.h>

#include <lua.h>
#include <lauxlib.h>
#include <lualib.h>
#include <jansson.h>

#include "scripting_api.h"
#include "scripting_api_internal.h"
#include "scripting_handle.h"
#include "lua_context.h"

#include <src/api/conduit/conduit_helpers.h>
#include <src/api/conduit/helpers/claim_params.h>
#include <src/api/auth/auth_service.h>
#include <src/database/database_pending.h>
#include "scripting.h"
#include "scripting_session.h"

int get_default_query_timeout(void);

int H_lua_submit_query(lua_State* L,
                       const char* db_name,
                       const char* sql,
                       const char* params_json,
                       int timeout_seconds,
                       const char* call_label) {
    if (!L || !sql) {
        H_Handle* h = H_Handle_new(L, H_HK_QUERY);
        if (h) {
            h->error = strdup("H.query: NULL sql argument");
        }
        return 1;
    }

    char* resolve_err = NULL;
    DatabaseQueue* dbq = resolve_db_queue(db_name, &resolve_err);
    if (!dbq) {
        H_Handle* h = H_Handle_new(L, H_HK_QUERY);
        if (h && resolve_err) {
            h->error = resolve_err;
        } else {
            free(resolve_err);
        }
        return 1;
    }

    char* query_id = generate_query_id();
    if (!query_id) {
        H_Handle* h = H_Handle_new(L, H_HK_QUERY);
        if (h) {
            h->error = strdup("H.query: failed to generate query_id");
        }
        return 1;
    }

    DatabaseQuery db_query = {
        .query_id = query_id,
        .query_template = strdup(sql),
        .parameter_json = params_json ? strdup(params_json) : NULL,
        .queue_type_hint = 0,
        .submitted_at = time(NULL),
        .processed_at = 0,
        .retry_count = 0,
        .error_message = NULL
    };
    if (!db_query.query_template) {
        free(query_id);
        free(db_query.parameter_json);
        H_Handle* h = H_Handle_new(L, H_HK_QUERY);
        if (h) {
            h->error = strdup("H.query: failed to duplicate SQL");
        }
        return 1;
    }

    /*
     * Register the pending waiter BEFORE queue submit. On fast backends
     * (notably SQLite) the worker can finish and signal before H.wait
     * would otherwise register, which discarded the result ("Query result
     * not found for signaling") and left the waiter blocked until timeout
     * — hanging test_43 SQLite shutdown. Mirrors the conduit/orchestrator
     * register-then-submit order.
     */
    int wait_timeout = timeout_seconds > 0 ? timeout_seconds : get_default_query_timeout();
    PendingResultManager* pending_mgr = get_pending_result_manager();
    PendingQueryResult* pending = NULL;
    if (pending_mgr) {
        pending = pending_result_register(pending_mgr, query_id, wait_timeout, SR_SCRIPTING);
    }
    if (!pending) {
        free(query_id);
        free(db_query.query_template);
        free(db_query.parameter_json);
        H_Handle* h = H_Handle_new(L, H_HK_QUERY);
        if (h) {
            char buf[128];
            snprintf(buf, sizeof(buf), "%s: failed to register pending result", call_label);
            h->error = strdup(buf);
        }
        return 1;
    }

    if (!database_queue_submit_query(dbq, &db_query)) {
        pending_result_unregister(pending_mgr, pending, SR_SCRIPTING);
        free(query_id);
        free(db_query.query_template);
        free(db_query.parameter_json);
        H_Handle* h = H_Handle_new(L, H_HK_QUERY);
        if (h) {
            char buf[128];
            snprintf(buf, sizeof(buf), "%s: database submit failed", call_label);
            h->error = strdup(buf);
        }
        return 1;
    }

    H_Handle* h = H_Handle_new(L, H_HK_QUERY);
    if (!h) {
        pending_result_unregister(pending_mgr, pending, SR_SCRIPTING);
        free(query_id);
        free(db_query.query_template);
        free(db_query.parameter_json);
        return 0;
    }
    h->query_id = query_id;
    h->db_queue = dbq;
    h->pending_query = pending;
    free(db_query.query_template);
    free(db_query.parameter_json);
    return 1;
}

/*
 * H.query(sql, params, opts?) -> handle
 */
int H_lua_query(lua_State* L) {
    int nargs = lua_gettop(L);
    if (nargs < 1) {
        H_Handle* h = H_Handle_new(L, H_HK_QUERY);
        if (h) h->error = strdup("H.query: missing sql argument");
        return 1;
    }
    const char* sql = luaL_checkstring(L, 1);
    if (!sql) {
        H_Handle* h = H_Handle_new(L, H_HK_QUERY);
        if (h) h->error = strdup("H.query: sql is not a string");
        return 1;
    }

    char* params_json = NULL;
    if (nargs >= 2 && !lua_isnil(L, 2)) {
        params_json = H_lua_params_to_json(L, 2);
    }

    int timeout = get_default_query_timeout();
    if (nargs >= 3 && lua_istable(L, 3)) {
        lua_getfield(L, 3, "timeout");
        if (lua_isnumber(L, -1)) {
            int t = (int)lua_tonumber(L, -1);
            if (t > 0) timeout = t;
        }
        lua_pop(L, 1);
    }

    scripting_claim_decision_t decision =
        scripting_claim_decide(L, NULL, params_json, NULL);
    if (decision.kind != SCRIPTING_CLAIM_OK) {
        int refused = scripting_query_claim_error(L, &decision);
        free(params_json);
        return refused;
    }

    int pushed = H_lua_submit_query(L, NULL, sql, params_json, timeout, "H.query");
    free(params_json);
    if (pushed == 0) {
        return 0;
    }
    return pushed;
}

/*
 * H.altquery(database_name, sql, params, opts?) -> handle
 */
int H_lua_altquery(lua_State* L) {
    int nargs = lua_gettop(L);
    if (nargs < 2) {
        H_Handle* h = H_Handle_new(L, H_HK_QUERY);
        if (h) {
            h->error = strdup("H.altquery: missing database_name or sql argument");
        }
        return 1;
    }
    const char* db_name = luaL_checkstring(L, 1);
    const char* sql = luaL_checkstring(L, 2);
    if (!db_name || !*db_name) {
        H_Handle* h = H_Handle_new(L, H_HK_QUERY);
        if (h) h->error = strdup("H.altquery: database_name is empty");
        return 1;
    }
    if (!sql) {
        H_Handle* h = H_Handle_new(L, H_HK_QUERY);
        if (h) h->error = strdup("H.altquery: sql is not a string");
        return 1;
    }

    char* params_json = NULL;
    if (nargs >= 3 && !lua_isnil(L, 3)) {
        params_json = H_lua_params_to_json(L, 3);
    }

    int timeout = get_default_query_timeout();
    if (nargs >= 4 && lua_istable(L, 4)) {
        lua_getfield(L, 4, "timeout");
        if (lua_isnumber(L, -1)) {
            int t = (int)lua_tonumber(L, -1);
            if (t > 0) timeout = t;
        }
        lua_pop(L, 1);
    }

    scripting_claim_decision_t decision =
        scripting_claim_decide(L, db_name, params_json, NULL);
    if (decision.kind != SCRIPTING_CLAIM_OK) {
        int refused = scripting_query_claim_error(L, &decision);
        free(params_json);
        return refused;
    }

    int pushed = H_lua_submit_query(L, db_name, sql, params_json, timeout, "H.altquery");
    free(params_json);
    if (pushed == 0) {
        return 0;
    }
    return pushed;
}

int scripting_query_claim_error(lua_State* L,
                                const scripting_claim_decision_t* decision) {
    char* message = NULL;
    H_Handle* h;

    if (!decision) {
        return 0;
    }
    if (decision->kind == SCRIPTING_CLAIM_STORAGE_FAILED) {
        message = strdup("session claims unavailable");
    } else if (decision->kind == SCRIPTING_CLAIM_MISSING) {
        char buf[160];
        snprintf(buf, sizeof(buf), "%s%s",
                 CONDUIT_CLAIM_MISSING_PREFIX,
                 decision->failed_name ? decision->failed_name : "");
        message = strdup(buf);
    } else {
        message = strdup(CONDUIT_CLAIM_MISMATCH_ERROR);
    }
    h = H_Handle_new(L, H_HK_QUERY);
    if (h) {
        h->error = message;
    } else {
        free(message);
    }
    return 1;
}

jwt_validation_result_t scripting_authquery_take_jwt(const char* token,
                                                     char** err_out) {
    jwt_validation_result_t empty;
    jwt_validation_result_t result;

    memset(&empty, 0, sizeof(empty));
    if (err_out) {
        *err_out = NULL;
    }
    if (!token || !*token) {
        if (err_out) {
            *err_out = strdup("H.authquery: empty token");
        }
        return empty;
    }

    result = validate_jwt(token, NULL);
    if (!result.valid) {
        if (err_out) {
            char buf[256];
            snprintf(buf, sizeof(buf),
                     "H.authquery: JWT validation failed (error %d)",
                     (int)result.error);
            *err_out = strdup(buf);
        }
        free_jwt_validation_result(&result);
        return empty;
    }
    if (!result.claims || !result.claims->database ||
        !*result.claims->database) {
        if (err_out) {
            *err_out = strdup("H.authquery: JWT has no database claim");
        }
        free_jwt_validation_result(&result);
        return empty;
    }
    return result;
}

char* validate_jwt_and_get_db(const char* token, char** err_out) {
    jwt_validation_result_t result = scripting_authquery_take_jwt(token, err_out);
    char* db = NULL;

    if (!result.valid || !result.claims || !result.claims->database) {
        free_jwt_validation_result(&result);
        return NULL;
    }
    db = strdup(result.claims->database);
    free_jwt_validation_result(&result);
    return db;
}

/*
 * H.authquery(token, sql, params, opts?) -> handle
 */
int H_lua_authquery(lua_State* L) {
    int nargs = lua_gettop(L);
    if (nargs < 2) {
        H_Handle* h = H_Handle_new(L, H_HK_QUERY);
        if (h) {
            h->error = strdup("H.authquery: missing token or sql argument");
        }
        return 1;
    }
    const char* token = luaL_checkstring(L, 1);
    const char* sql = luaL_checkstring(L, 2);
    if (!token) {
        H_Handle* h = H_Handle_new(L, H_HK_QUERY);
        if (h) h->error = strdup("H.authquery: token is not a string");
        return 1;
    }
    if (!sql) {
        H_Handle* h = H_Handle_new(L, H_HK_QUERY);
        if (h) h->error = strdup("H.authquery: sql is not a string");
        return 1;
    }

    char* jwt_err = NULL;
    jwt_validation_result_t jwt = scripting_authquery_take_jwt(token, &jwt_err);
    if (!jwt.valid || !jwt.claims) {
        H_Handle* h = H_Handle_new(L, H_HK_QUERY);
        if (h && jwt_err) {
            h->error = jwt_err;
        } else {
            free(jwt_err);
        }
        free_jwt_validation_result(&jwt);
        return 1;
    }

    char* params_json = NULL;
    if (nargs >= 3 && !lua_isnil(L, 3)) {
        params_json = H_lua_params_to_json(L, 3);
    }

    int timeout = get_default_query_timeout();
    if (nargs >= 4 && lua_istable(L, 4)) {
        lua_getfield(L, 4, "timeout");
        if (lua_isnumber(L, -1)) {
            int t = (int)lua_tonumber(L, -1);
            if (t > 0) timeout = t;
        }
        lua_pop(L, 1);
    }

    scripting_claim_decision_t decision =
        scripting_claim_decide(L, jwt.claims->database, params_json, jwt.claims);
    char* db = strdup(jwt.claims->database);
    free_jwt_validation_result(&jwt);
    if (decision.kind != SCRIPTING_CLAIM_OK) {
        free(db);
        int refused = scripting_query_claim_error(L, &decision);
        free(params_json);
        return refused;
    }
    if (!db) {
        free(params_json);
        H_Handle* h = H_Handle_new(L, H_HK_QUERY);
        if (h) {
            h->error = strdup("H.authquery: JWT has no database claim");
        }
        return 1;
    }

    int pushed = H_lua_submit_query(L, db, sql, params_json, timeout, "H.authquery");
    free(db);
    free(params_json);
    if (pushed == 0) {
        return 0;
    }
    return pushed;
}