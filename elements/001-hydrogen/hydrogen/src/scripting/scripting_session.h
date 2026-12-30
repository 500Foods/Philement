/*
 * Trusted session claims for a running lua_State.
 *
 * The Lua-visible params._hydrogen.session is a copy the script can
 * change. Enforcement reads this table, which the script cannot see.
 * Slots use the process allocator. Unity malloc-failure injection must
 * not drop a bound session, so this file is compiled without
 * USE_MOCK_SYSTEM.
 *
 * A slot exists when the script was invoked with a Hydrogen JWT
 * (script endpoint or MCP), even if the session object is NULL.
 * Orchestrator and webhook jobs are not bound.
 */

#ifndef HYDROGEN_SCRIPTING_SESSION_H
#define HYDROGEN_SCRIPTING_SESSION_H

#include <stdbool.h>

#include <jansson.h>
#include <lua.h>

#include <src/api/auth/auth_service.h>

typedef enum {
    SCRIPTING_SESSION_UNBOUND = 0,
    SCRIPTING_SESSION_EXPORTED,
    SCRIPTING_SESSION_COPY_FAILED
} scripting_session_export_status_t;

typedef struct {
    scripting_session_export_status_t status;
    int user_id;
    char *database;
    json_t *session;
    char *jwt_hash;
} ScriptingSessionView;

typedef enum {
    SCRIPTING_CLAIM_OK = 0,
    SCRIPTING_CLAIM_MISSING,
    SCRIPTING_CLAIM_MISMATCH,
    SCRIPTING_CLAIM_STORAGE_FAILED
} scripting_claim_kind_t;

typedef struct scripting_claim_decision {
    scripting_claim_kind_t kind;
    const char *failed_name;
} scripting_claim_decision_t;

/*
 * Bind L to a session. database and session may be NULL. session, when
 * set, must be a JSON object and is deep-copied. Returns false when
 * storage fails. The caller still owns session.
 */
bool scripting_session_bind(lua_State *L, int user_id, const char *database,
                            json_t *session);

/* Store the Hydrogen JWT hash for H.idp. NULL or empty clears it.
 * Creates the slot when the state is not already bound. */
bool scripting_session_set_jwt_hash(lua_State *L, const char *hash);

/* Caller frees the returned copy. NULL when no hash is stored. */
char *scripting_session_jwt_hash(const lua_State *L);

/*
 * Bind from the scoreboard's compact JSON. NULL or empty session_json
 * stores no object. Invalid JSON returns false.
 */
bool scripting_session_bind_json(lua_State *L, int user_id,
                                 const char *database,
                                 const char *session_json);

void scripting_session_clear(const lua_State *L);

/*
 * Copy the bind into out. EXPORTED owns database and session; release
 * them with scripting_session_release. Do not free them with free().
 */
scripting_session_export_status_t scripting_session_export(const lua_State *L,
                                                           ScriptingSessionView *out);

void scripting_session_release(ScriptingSessionView *view);

/*
 * Copy from onto to. Unbound is success and leaves to unchanged.
 * Returns false when from is bound and the copy cannot be stored.
 */
bool scripting_session_copy_state(const lua_State *from, lua_State *to);

/*
 * Same name resolution as resolve_db_queue. The pointer is not owned.
 * NULL when no name can be chosen.
 */
const char *scripting_claim_target_name(const char *db_name);

/*
 * Enabled connection whose connection_name equals target, otherwise
 * the enabled connection whose name equals target.
 */
const struct DatabaseConnection *scripting_claim_connection(const char *target);

/*
 * token_claims non-NULL: enforce that token and ignore the Lua bind.
 * token_claims NULL: enforce the Lua bind, or OK when L is unbound.
 * NULL params_json is an empty parameter list. failed_name is a
 * literal or config storage. query_ref logged as 0.
 */
scripting_claim_decision_t scripting_claim_decide(const lua_State *L,
                                                  const char *db_name,
                                                  const char *params_json,
                                                  const jwt_claims_t *token_claims);

/* Caller holds the session lock. A hole has a NULL state. */
typedef struct ScriptingSessionSlot {
    lua_State *state;
    int user_id;
    char *database;
    json_t *session;
    char *jwt_hash;
} ScriptingSessionSlot;

bool scripting_session_grow(void);
ScriptingSessionSlot *scripting_session_slot(const lua_State *L, bool create);
void scripting_session_install(ScriptingSessionSlot *slot, lua_State *L,
                               int user_id, char *database, json_t *session);

/* Free every slot and the table. Safe to call more than once. */
void scripting_session_shutdown(void);

#endif /* HYDROGEN_SCRIPTING_SESSION_H */
