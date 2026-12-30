/*
 * Trusted session claims for one lua_State.
 *
 * The table is the process allocator. This file is compiled without
 * USE_MOCK_SYSTEM so a Unity malloc-failure injection cannot drop a
 * bind. Callers free an exported view with scripting_session_release.
 */

#include <src/hydrogen.h>

#include <pthread.h>
#include <stdlib.h>
#include <string.h>

#include <jansson.h>

#include "scripting_session.h"

#include <src/api/conduit/helpers/claim_params.h>
#include <src/config/config_databases.h>
#include <src/database/database_params.h>

static ScriptingSessionSlot *g_slots = NULL;
static size_t g_slot_count = 0;
static size_t g_slot_cap = 0;
static pthread_mutex_t g_session_lock = PTHREAD_MUTEX_INITIALIZER;

bool scripting_session_grow(void) {
    size_t next = g_slot_cap == 0 ? 8 : g_slot_cap * 2;
    ScriptingSessionSlot *grown = realloc(g_slots, next * sizeof(*grown));
    if (!grown) {
        return false;
    }
    memset(grown + g_slot_cap, 0, (next - g_slot_cap) * sizeof(*grown));
    g_slots = grown;
    g_slot_cap = next;
    return true;
}

ScriptingSessionSlot *scripting_session_slot(const lua_State *L, bool create) {
    size_t i;
    ScriptingSessionSlot *hole = NULL;

    if (!L) {
        return NULL;
    }
    for (i = 0; i < g_slot_count; i++) {
        if (g_slots[i].state == L) {
            return &g_slots[i];
        }
        if (!hole && !g_slots[i].state) {
            hole = &g_slots[i];
        }
    }
    if (!create) {
        return NULL;
    }
    if (hole) {
        return hole;
    }
    if (g_slot_count >= g_slot_cap && !scripting_session_grow()) {
        return NULL;
    }
    return &g_slots[g_slot_count++];
}

void scripting_session_install(ScriptingSessionSlot *slot, lua_State *L,
                               int user_id, char *database, json_t *session) {
    if (!slot) {
        free(database);
        json_decref(session);
        return;
    }
    free(slot->database);
    json_decref(slot->session);
    free(slot->jwt_hash);
    slot->jwt_hash = NULL;
    slot->state = L;
    slot->user_id = user_id;
    slot->database = database;
    slot->session = session;
}

bool scripting_session_bind(lua_State *L, int user_id, const char *database,
                            json_t *session) {
    json_t *copy = NULL;
    char *db = NULL;
    ScriptingSessionSlot *slot;

    if (!L) {
        return false;
    }
    if (session) {
        if (!json_is_object(session)) {
            return false;
        }
        copy = json_deep_copy(session);
        if (!copy) {
            return false;
        }
    }
    if (database && database[0] != '\0') {
        db = strdup(database);
        if (!db) {
            json_decref(copy);
            return false;
        }
    }

    pthread_mutex_lock(&g_session_lock);
    slot = scripting_session_slot(L, true);
    if (!slot) {
        pthread_mutex_unlock(&g_session_lock);
        free(db);
        json_decref(copy);
        return false;
    }
    scripting_session_install(slot, L, user_id, db, copy);
    pthread_mutex_unlock(&g_session_lock);
    return true;
}

bool scripting_session_bind_json(lua_State *L, int user_id,
                                 const char *database,
                                 const char *session_json) {
    json_t *session = NULL;
    json_error_t err;
    bool ok;

    if (session_json && session_json[0] != '\0') {
        session = json_loads(session_json, 0, &err);
        if (!json_is_object(session)) {
            json_decref(session);
            return false;
        }
    }
    ok = scripting_session_bind(L, user_id, database, session);
    json_decref(session);
    return ok;
}

void scripting_session_clear(const lua_State *L) {
    ScriptingSessionSlot *slot;

    if (!L) {
        return;
    }
    pthread_mutex_lock(&g_session_lock);
    slot = scripting_session_slot(L, false);
    if (slot) {
        free(slot->database);
        free(slot->jwt_hash);
        json_decref(slot->session);
        memset(slot, 0, sizeof(*slot));
    }
    pthread_mutex_unlock(&g_session_lock);
}

void scripting_session_shutdown(void) {
    size_t i;

    pthread_mutex_lock(&g_session_lock);
    for (i = 0; i < g_slot_count; i++) {
        free(g_slots[i].database);
        free(g_slots[i].jwt_hash);
        json_decref(g_slots[i].session);
        g_slots[i].database = NULL;
        g_slots[i].session = NULL;
        g_slots[i].state = NULL;
    }
    free(g_slots);
    g_slots = NULL;
    g_slot_count = 0;
    g_slot_cap = 0;
    pthread_mutex_unlock(&g_session_lock);
}

scripting_session_export_status_t scripting_session_export(const lua_State *L,
                                                           ScriptingSessionView *out) {
    ScriptingSessionSlot *slot;
    char *db = NULL;
    json_t *copy = NULL;

    if (!out) {
        return SCRIPTING_SESSION_COPY_FAILED;
    }
    memset(out, 0, sizeof(*out));
    if (!L) {
        out->status = SCRIPTING_SESSION_UNBOUND;
        return out->status;
    }

    pthread_mutex_lock(&g_session_lock);
    slot = scripting_session_slot(L, false);
    if (!slot || !slot->state) {
        pthread_mutex_unlock(&g_session_lock);
        out->status = SCRIPTING_SESSION_UNBOUND;
        return out->status;
    }
    if (slot->database) {
        db = strdup(slot->database);
        if (!db) {
            pthread_mutex_unlock(&g_session_lock);
            out->status = SCRIPTING_SESSION_COPY_FAILED;
            return out->status;
        }
    }
    if (slot->session) {
        copy = json_deep_copy(slot->session);
        if (!copy) {
            pthread_mutex_unlock(&g_session_lock);
            free(db);
            out->status = SCRIPTING_SESSION_COPY_FAILED;
            return out->status;
        }
    }
    out->user_id = slot->user_id;
    if (slot->jwt_hash) {
        char *hash = strdup(slot->jwt_hash);
        if (!hash) {
            pthread_mutex_unlock(&g_session_lock);
            free(db);
            json_decref(copy);
            out->status = SCRIPTING_SESSION_COPY_FAILED;
            return out->status;
        }
        out->jwt_hash = hash;
    }
    pthread_mutex_unlock(&g_session_lock);
    out->database = db;
    out->session = copy;
    out->status = SCRIPTING_SESSION_EXPORTED;
    return out->status;
}

void scripting_session_release(ScriptingSessionView *view) {
    if (!view) {
        return;
    }
    free(view->database);
    free(view->jwt_hash);
    json_decref(view->session);
    memset(view, 0, sizeof(*view));
}

bool scripting_session_copy_state(const lua_State *from, lua_State *to) {
    ScriptingSessionView view;
    bool ok;

    memset(&view, 0, sizeof(view));
    if (scripting_session_export(from, &view) == SCRIPTING_SESSION_UNBOUND) {
        return true;
    }
    if (view.status != SCRIPTING_SESSION_EXPORTED) {
        return false;
    }
    ok = scripting_session_bind(to, view.user_id, view.database, view.session);
    if (ok && view.jwt_hash) {
        ok = scripting_session_set_jwt_hash(to, view.jwt_hash);
    }
    scripting_session_release(&view);
    return ok;
}

bool scripting_session_set_jwt_hash(lua_State *L, const char *hash) {
    char *copy = NULL;
    ScriptingSessionSlot *slot;

    if (!L) return false;
    if (hash && hash[0] != '\0') {
        copy = strdup(hash);
        if (!copy) return false;
    }
    pthread_mutex_lock(&g_session_lock);
    slot = scripting_session_slot(L, true);
    if (!slot) {
        pthread_mutex_unlock(&g_session_lock);
        free(copy);
        return false;
    }
    if (!slot->state) slot->state = L;
    free(slot->jwt_hash);
    slot->jwt_hash = copy;
    pthread_mutex_unlock(&g_session_lock);
    return true;
}

char *scripting_session_jwt_hash(const lua_State *L) {
    ScriptingSessionSlot *slot;
    char *copy = NULL;

    if (!L) return NULL;
    pthread_mutex_lock(&g_session_lock);
    slot = scripting_session_slot(L, false);
    if (slot && slot->state && slot->jwt_hash) copy = strdup(slot->jwt_hash);
    pthread_mutex_unlock(&g_session_lock);
    return copy;
}

const char *scripting_claim_target_name(const char *db_name) {
    if (db_name && db_name[0] != '\0') {
        return db_name;
    }
    if (!app_config) {
        return NULL;
    }
    if (app_config->scripting.DefaultDatabase &&
        app_config->scripting.DefaultDatabase[0] != '\0') {
        return app_config->scripting.DefaultDatabase;
    }
    if (app_config->databases.connection_count == 1 &&
        app_config->databases.connections[0].name &&
        app_config->databases.connections[0].name[0] != '\0') {
        return app_config->databases.connections[0].name;
    }
    return NULL;
}

const struct DatabaseConnection *scripting_claim_connection(const char *target) {
    const DatabaseConnection *by_name;
    int i;

    if (!target || target[0] == '\0' || !app_config) {
        return NULL;
    }
    by_name = find_database_connection(&app_config->databases, target);
    if (by_name) {
        return by_name;
    }
    for (i = 0; i < app_config->databases.connection_count; i++) {
        const DatabaseConnection *conn = &app_config->databases.connections[i];
        if (conn->enabled && conn->name && strcmp(conn->name, target) == 0) {
            return conn;
        }
    }
    return NULL;
}

scripting_claim_decision_t scripting_claim_decide(const lua_State *L,
                                                  const char *db_name,
                                                  const char *params_json,
                                                  const jwt_claims_t *token_claims) {
    scripting_claim_decision_t out;
    ScriptingSessionView view;
    jwt_claims_t borrowed;
    const jwt_claims_t *claims = token_claims;

    memset(&out, 0, sizeof(out));
    out.kind = SCRIPTING_CLAIM_OK;
    memset(&view, 0, sizeof(view));
    memset(&borrowed, 0, sizeof(borrowed));

    if (!claims) {
        scripting_session_export_status_t status = scripting_session_export(L, &view);
        if (status == SCRIPTING_SESSION_UNBOUND) {
            return out;
        }
        if (status != SCRIPTING_SESSION_EXPORTED) {
            out.kind = SCRIPTING_CLAIM_STORAGE_FAILED;
            return out;
        }
        borrowed.user_id = view.user_id;
        borrowed.database = view.database;
        borrowed.session = view.session;
        claims = &borrowed;
    }

    {
        const char *target = scripting_claim_target_name(db_name);
        const DatabaseConnection *conn = scripting_claim_connection(target);

        if (conn && conn->claim_param_count > 0) {
            const char *text = params_json ? params_json : "{}";
            ParameterList *list = parse_typed_parameters(text, SR_SCRIPTING);
            if (!list) {
                conduit_claim_log(CONDUIT_CLAIM_MISMATCH_ERROR, 0,
                                  claims->user_id, "(params)");
                out.kind = SCRIPTING_CLAIM_MISMATCH;
                out.failed_name = "(params)";
            } else {
                conduit_claim_result_t result =
                    conduit_enforce_claim_params(conn, claims, list, 0);
                free_parameter_list(list);
                if (result.status == CONDUIT_CLAIM_MISSING) {
                    out.kind = SCRIPTING_CLAIM_MISSING;
                    out.failed_name = result.failed_name;
                } else if (result.status == CONDUIT_CLAIM_MISMATCH) {
                    out.kind = SCRIPTING_CLAIM_MISMATCH;
                    out.failed_name = result.failed_name;
                }
            }
        }
    }

    scripting_session_release(&view);
    return out;
}
