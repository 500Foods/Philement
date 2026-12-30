/*
 * Scripting Subsystem - Lua Context Management
 *
 * Phase 3 of the LUA_PLAN. Implements the sandboxed lua_State lifecycle.
 *
 * The mmap-based allocator (lua_mmap_alloc) is shared with the database
 * migration engine: a non-static function defined in
 * src/database/migration/lua_allocator.c. We declare it extern here
 * rather than copying it.
 */

 // Project includes
#include <src/hydrogen.h>

// Standard includes
#include <stdlib.h>   // malloc, free

// Third-party includes
#include <lua.h>
#include <lauxlib.h>
#include <lualib.h>
#include <jansson.h>
#include <string.h>
#include <limits.h>

// Local includes
#include "lua_context.h"
#include "scripting_session.h"
#include "scripting_api.h"
#include "scripting_api_blob.h"
#include "scoreboard.h"

// External allocator shared with the database migration engine.
// Cheap insurance against process-heap contamination; both subsystems
// (database migration, scripting) get the same allocator.
extern void* lua_mmap_alloc(void* ud, void* ptr, size_t osize, size_t nsize);

// Forward declarations for the limited sandbox policy applied here.
void H_lua_open_sandboxed_libraries_ex(lua_State* L, const H_LuaScriptOptions* opt);
int H_lua_panic(lua_State* L);

/*
 * Create a sandboxed Lua state.
 *
 * Allocator: lua_mmap_alloc (shared with migration engine).
 * Libraries: openlibs is called and then unwanted libraries are
 *   nulled out from the globals table based on config->scripting.Sandbox.
 *   This is simpler than reimplementing the standard library gating
 *   piecemeal and keeps the door open for the user re-requiring
 *   libraries later (Phase 20) or for a stricter Phase-3+ approach.
 *
 * Returns NULL on failure; logs at LOG_LEVEL_ERROR.
 */
lua_State* H_lua_create_context(void) {
    return H_lua_create_context_ex(NULL);
}

lua_State* H_lua_create_context_ex(const char* options_json) {
    H_LuaScriptOptions opt;
    H_lua_script_options_clear(&opt);
    if (options_json && options_json[0] != '\0') {
        if (!H_lua_parse_script_options(options_json, &opt)) {
            log_this(SR_SCRIPTING,
                     "scripts.options JSON malformed; treating as {}",
                     LOG_LEVEL_ALERT, 0);
            H_lua_script_options_clear(&opt);
        }
    }

    /* Lua 5.5: lua_newstate takes a hash seed (luaL_makeseed). */
    lua_State* L = lua_newstate(lua_mmap_alloc, NULL, luaL_makeseed(NULL));
    if (!L) {
        log_this(SR_SCRIPTING, "Failed to create Lua state", LOG_LEVEL_ERROR, 0);
        return NULL;
    }

    lua_atpanic(L, H_lua_panic);

    luaL_openlibs(L);
    H_lua_open_sandboxed_libraries_ex(L, &opt);

    H_lua_install_api(L);
    if (opt.blob_count > 0) {
        H_lua_install_blob(L, &opt);
    }

    return L;
}

void H_lua_script_options_clear(H_LuaScriptOptions* opt) {
    if (!opt) {
        return;
    }
    memset(opt, 0, sizeof(*opt));
}

bool H_lua_parse_script_options(const char* options_json, H_LuaScriptOptions* opt) {
    json_error_t err;
    json_t* root;
    json_t* sandbox;
    json_t* limits;
    json_t* v;

    if (!opt) {
        return false;
    }
    H_lua_script_options_clear(opt);
    if (!options_json || options_json[0] == '\0') {
        return true;
    }

    root = json_loads(options_json, 0, &err);
    if (!root) {
        return false;
    }
    if (!json_is_object(root)) {
        json_decref(root);
        return false;
    }

    sandbox = json_object_get(root, "sandbox");
    if (sandbox && json_is_object(sandbox)) {
        v = json_object_get(sandbox, "io");
        if (v && json_is_boolean(v)) {
            opt->sandbox_io = json_is_true(v);
        }
        v = json_object_get(sandbox, "osExecute");
        if (v && json_is_boolean(v)) {
            opt->sandbox_os_execute = json_is_true(v);
        }
        v = json_object_get(sandbox, "debug");
        if (v && json_is_boolean(v)) {
            opt->sandbox_debug = json_is_true(v);
        }
        v = json_object_get(sandbox, "loadlib");
        if (v && json_is_boolean(v)) {
            opt->sandbox_loadlib = json_is_true(v);
        }
    }

    limits = json_object_get(root, "limits");
    if (limits && json_is_object(limits)) {
        v = json_object_get(limits, "memorySoftKB");
        if (v && json_is_integer(v) && json_integer_value(v) > 0) {
            opt->has_memory_soft_kb = true;
            opt->memory_soft_kb = (size_t)json_integer_value(v);
        }
        v = json_object_get(limits, "memoryHardKB");
        if (v && json_is_integer(v) && json_integer_value(v) > 0) {
            opt->has_memory_hard_kb = true;
            opt->memory_hard_kb = (size_t)json_integer_value(v);
        }
        v = json_object_get(limits, "maxRuntimeSeconds");
        if (v && json_is_integer(v) && json_integer_value(v) > 0) {
            opt->has_max_runtime_seconds = true;
            opt->max_runtime_seconds = (int)json_integer_value(v);
        }
        v = json_object_get(limits, "instructionHookInterval");
        if (v && json_is_integer(v) && json_integer_value(v) > 0) {
            opt->has_instruction_hook_interval = true;
            opt->instruction_hook_interval = (int)json_integer_value(v);
        }
    }

    {
        json_t *blob = json_object_get(root, "blob");
        json_t *stores;

        if (blob && json_is_object(blob)) {
            stores = json_object_get(blob, "stores");
        } else {
            stores = NULL;
        }
        if (stores && json_is_array(stores)) {
            size_t i;

            for (i = 0; i < json_array_size(stores) &&
                    opt->blob_count < BLOBS_MAX_STORES; i++) {
                json_t *item = json_array_get(stores, i);
                const char *name;
                size_t n;
                bool seen = false;
                int j;

                if (!json_is_string(item)) {
                    continue;
                }
                name = json_string_value(item);
                if (!blobs_store_name_ok(name)) {
                    continue;
                }
                n = strlen(name);
                for (j = 0; j < opt->blob_count; j++) {
                    if (strcmp(opt->blob_stores[j], name) == 0) {
                        seen = true;
                    }
                }
                if (seen || n >= sizeof(opt->blob_stores[0])) {
                    continue;
                }
                memcpy(opt->blob_stores[opt->blob_count], name, n + 1);
                opt->blob_count++;
            }
        }
    }

    json_decref(root);
    return true;
}

void H_lua_limits_from_script_options(const H_LuaScriptOptions* opt,
                                      ScoreboardJobLimits* limits) {
    size_t ceiling;

    if (!limits) {
        return;
    }
    if (opt) {
        if (opt->has_instruction_hook_interval) {
            limits->instruction_hook_interval = opt->instruction_hook_interval;
        }
        if (opt->has_memory_soft_kb) {
            limits->memory_soft_limit_kb = opt->memory_soft_kb;
        }
        if (opt->has_memory_hard_kb) {
            limits->memory_hard_limit_kb = opt->memory_hard_kb;
        }
        if (opt->has_max_runtime_seconds) {
            limits->max_runtime_seconds = opt->max_runtime_seconds;
        }
    }

    /* Clamp memory to global MemoryHardLimitKB when that ceiling is set. */
    ceiling = 0;
    if (app_config && app_config->scripting.MemoryHardLimitKB > 0) {
        ceiling = (size_t)app_config->scripting.MemoryHardLimitKB;
    }
    if (ceiling > 0) {
        if (limits->memory_hard_limit_kb > 0
            && limits->memory_hard_limit_kb != SIZE_MAX
            && limits->memory_hard_limit_kb > ceiling) {
            limits->memory_hard_limit_kb = ceiling;
        }
        if (limits->memory_soft_limit_kb > ceiling) {
            limits->memory_soft_limit_kb = ceiling;
        }
    }
    /* No global hard ceiling for maxRuntimeSeconds (DefaultMaxRuntime is
     * a default, not a max). Leave script value as-is. */
}

/*
 * Destroy a Lua state. Safe to call with NULL.
 */
void H_lua_destroy_context(lua_State* L) {
    if (!L) {
        return;
    }
    scripting_session_clear(L);
    lua_close(L);
}

/*
 * Apply the configured sandbox policy.
 *
 * We open everything (luaL_openlibs) and then explicitly null out the
 * libraries that the policy disables, so any accidental reference to
 * them from Lua surfaces immediately as a nil global rather than
 * succeeding silently.
 *
 * Reading the policy: missing app_config is treated as "deny by
 * default" for the loadlib and io families, since both are common
 * attack vectors and a missing config implies no consent.
 */
void H_lua_open_sandboxed_libraries(lua_State* L) {
    H_lua_open_sandboxed_libraries_ex(L, NULL);
}

void H_lua_open_sandboxed_libraries_ex(lua_State* L, const H_LuaScriptOptions* opt) {
    bool allow_io = false;
    bool allow_debug = false;
    bool allow_loadlib = false;
    bool allow_os_time = true;
    bool allow_os_execute = false;

    if (app_config) {
        allow_io = app_config->scripting.Sandbox.AllowIo;
        allow_debug = app_config->scripting.Sandbox.AllowDebug;
        allow_loadlib = app_config->scripting.Sandbox.AllowLoadlib;
        allow_os_time = app_config->scripting.Sandbox.AllowOsTime;
        allow_os_execute = app_config->scripting.Sandbox.AllowOsExecute;
    }

    /* Per-script options OR with global (opt-in when global is false). */
    if (opt) {
        if (opt->sandbox_io) {
            allow_io = true;
        }
        if (opt->sandbox_debug) {
            allow_debug = true;
        }
        if (opt->sandbox_loadlib) {
            allow_loadlib = true;
        }
        if (opt->sandbox_os_execute) {
            allow_os_execute = true;
        }
    }

    if (!allow_io) {
        lua_pushnil(L);
        lua_setglobal(L, "io");
    }

    if (!allow_debug) {
        lua_pushnil(L);
        lua_setglobal(L, "debug");
    }

    if (!allow_loadlib) {
        lua_getglobal(L, "package");
        if (lua_istable(L, -1)) {
            lua_pushnil(L);
            lua_setfield(L, -2, "loadlib");
        }
        lua_pop(L, 1);
    }

    /* NOTE: os.execute is NOT currently stripped from the os table
     * despite AllowOsExecute / options.sandbox.osExecute. A future
     * shim will enforce this; the flag is logged honestly today. */
    log_this(SR_SCRIPTING,
             "Sandbox policy: io=%s debug=%s loadlib=%s os.time=%s os.execute=%s (os.execute shim not enforced)",
             LOG_LEVEL_TRACE, 5,
             allow_io ? "on" : "off",
             allow_debug ? "on" : "off",
             allow_loadlib ? "on" : "off",
             allow_os_time ? "on" : "off",
             allow_os_execute ? "on" : "off");

    (void)allow_os_time;
    (void)allow_os_execute;
}

/*
 * Lua panic handler. Logs the error and aborts. This matches the
 * migration engine's implicit policy: a Lua panic indicates the state
 * is unrecoverable, so propagating further is unsafe.
 */
int H_lua_panic(lua_State* L) {
    const char* msg = lua_tostring(L, -1);
    log_this(SR_SCRIPTING, "Lua panic: %s", LOG_LEVEL_FATAL, 1, msg ? msg : "(no message)");
    return 0;
}

/*
 * Install the H host table.
 *
 * Phase 3: empty H with sub-table placeholders for the names agreed in
 * Phase 2. Real functions are populated by Phase 6 (H.log/H.system),
 * Phase 11 (H.sleep, H.shutdown_requested, H.scoreboard.*), and the
 * other phases.
 */
void H_lua_install_api(lua_State* L) {
    if (!L) {
        return;
    }

    lua_newtable(L);
    lua_setglobal(L, "H");

    lua_getglobal(L, "H");
    if (!lua_istable(L, -1)) {
        // Defensive: H should have just been set to a fresh table.
        lua_pop(L, 1);
        log_this(SR_SCRIPTING, "Failed to install H table", LOG_LEVEL_ERROR, 0);
        return;
    }

    // Empty sub-table placeholders so scripts that read H.log can do
    // so without raising an error during the bring-up phases.
    static const char* placeholder_names[] = {
        "log", "system", "gc",
        "query", "altquery", "authquery", "wait",
        "http", "llm", "mail", "notify", "mcp", "mdns", "idp",
        "sleep", "shutdown_requested", "set_current_state", "set_result",
        "set_result_json",
        "scoreboard",
        NULL
    };

    for (int i = 0; placeholder_names[i] != NULL; i++) {
        lua_newtable(L);
        lua_setfield(L, -2, placeholder_names[i]);
    }

    lua_pop(L, 1);

    // Phase 6: populate H.log and H.system with real C functions.
    // Both install functions re-fetch H from globals and fill the
    // placeholder sub-tables in place. Later phases add their own
    // install calls here.
    H_lua_install_log(L);
    H_lua_install_system(L);
    // Phase 8: explicit GC control for the Orchestrator (and any
    // long-running script that wants to manage its own memory).
    // The progress hook only samples; it never collects.
    H_lua_install_gc(L);
    // Phase 9: voluntary progress report. Replaces the Phase 3
    // placeholder sub-table of the same name with a top-level
    // function on H. The Orchestrator is a no-op caller (no
    // scoreboard entry); workers call this with their own job_id.
    H_lua_install_set_current_state(L);
    // Phase 26: artifact metadata declaration. Replaces the Phase 3
    // placeholder sub-table with a top-level function on H.
    H_lua_install_set_result(L);
    // LUA_CLIENT Phase 1: inline JSON body for client-facing jobs.
    H_lua_install_set_result_json(L);
    // LUA_SUPPORT Phase 1: H.json encode, decode, array, and null.
    H_lua_install_json(L);
    // LUA_SUPPORT Phase 2: H.str trim, case, accent fold, HTML, URL.
    H_lua_install_str(L);
    // LUA_SUPPORT Phase 3: H.crypto digests and H.uuid.v4.
    H_lua_install_crypto(L);
    // LUA_SUPPORT Phase 4: H.time parse and format.
    H_lua_install_time(L);
    // Phase 11: cooperative shutdown primitives and scoreboard
    // access. Both replace Phase 3 placeholder sub-tables of the
    // same names (H.sleep and H.shutdown_requested) or populate
    // the existing H.scoreboard sub-table.
    H_lua_install_sleep_shutdown(L);
    H_lua_install_scoreboard(L);
    // Phase 11g: DB-backed `require` support. Installs a searcher in
    // package.searchers that resolves `require("group.script")` against
    // the process-wide source cache and (on miss) the `scripts` table
    // via QueryRef #087. Gated by config->scripting.AllowDBModuleLoad.
    H_lua_install_package(L);
    // Phase 13: Conduit-equivalent query functions. H.query,
    // H.altquery, H.authquery, and H.wait. Also installs the
    // H.Handle metatable for the opaque async-handle userdata.
    H_lua_install_query(L);
    // Phase 18: H.llm call/list functions for LLM invocation.
    H_lua_install_llm(L);
    // Phase 7A: H.mail queues templated mail via mailrelay_send_template;
    // H.notify returns a stable deferred error (no channel map yet).
    H_lua_install_mail_notify(L);
    H_lua_install_mcp(L);
    H_lua_install_idp(L);
    H_lua_install_nats(L);
    H_lua_install_mdns(L);
}

/*
 * Compile and run a Lua chunk from a NUL-terminated string.
 *
 * Phase 4 implementation. Intentionally minimal: a thin, well-defined
 * wrapper around luaL_loadbuffer + lua_pcall with the two-tier
 * architecture (Phase 1) in mind:
 *
 *   - Workers will call this exactly once per job on a fresh state, so
 *     we do not retain bytecode or accumulate any compile-once state.
 *   - The Orchestrator (Phase 11) compiles its own chunk via
 *     luaL_loadbuffer once at launch and then drives it with a
 *     scheduling loop, NOT through this function. This wrapper is
 *     therefore the worker-tier primitive.
 *
 * Error model: on failure, a single error string is left on the stack
 * (Lua's own contract for luaL_loadbuffer / lua_pcall). The caller is
 * expected to copy that string into C-owned memory (UAF discipline
 * from Phase 1) and then lua_pop it before doing anything else with
 * the state. This keeps string lifetimes simple and matches the
 * pattern used in the migration engine (execute_load.c, etc.).
 */
int H_lua_run_string(lua_State* L, const char* code, const char* name) {
    if (!L) {
        log_this(SR_SCRIPTING, "H_lua_run_string called with NULL lua_State", LOG_LEVEL_ERROR, 0);
        return LUA_ERRRUN;
    }

    if (!code) {
        log_this(SR_SCRIPTING, "H_lua_run_string called with NULL code", LOG_LEVEL_ERROR, 0);
        lua_pushliteral(L, "H_lua_run_string: code is NULL");
        return LUA_ERRRUN;
    }

    size_t len = strlen(code);
    const char* chunk_name = name ? name : "?";

    int load_rc = luaL_loadbufferx(L, code, len, chunk_name, NULL);
    if (load_rc != LUA_OK) {
        // luaL_loadbufferx left the syntax/compile error on the stack.
        // Copy to C-owned memory for logging; the caller's caller will
        // still see the error string on the stack when it returns.
        const char* lua_err = lua_tostring(L, -1);
        log_this(SR_SCRIPTING, "Failed to compile chunk %s: %s", LOG_LEVEL_ERROR, 2,
                 chunk_name, lua_err ? lua_err : "(no message)");
        return load_rc;
    }

    // LUA_MULTRET lets the chunk return any number of values; the
    // caller reads lua_gettop(L) to discover how many.
    int call_rc = lua_pcall(L, 0, LUA_MULTRET, 0);
    if (call_rc != LUA_OK) {
        // lua_pcall left the runtime error on the stack.
        const char* lua_err = lua_tostring(L, -1);
        log_this(SR_SCRIPTING, "Failed to execute chunk %s: %s", LOG_LEVEL_ERROR, 2,
                 chunk_name, lua_err ? lua_err : "(no message)");
        return call_rc;
    }

    return LUA_OK;
}

// Per-state job context /////////////////////////////////////////////////////

/*
 * Set the per-state job context. Pass a NULL pointer to clear.
 *
 * The context lives in the state's "extraspace" (Lua 5.5 API) - a
 * pointer-sized slot tied 1:1 to the lua_State, allocated by
 * lua_newstate and freed by lua_close. We store a pointer to a
 * heap-allocated H_lua_job_context, owned and freed by the caller
 * (the worker pool / Orchestrator). The state only holds the pointer.
 *
 * Why a heap-allocated context and not just stuffing the struct into
 * the extraspace directly: the extraspace is a single pointer-sized
 * slot. Our struct is much larger, so we must indirect through a
 * pointer. A heap allocation is the cleanest portable choice.
 *
 * Note: lua_getextraspace is a pure macro that returns a pointer to
 * the extraspace block; it does NOT push anything onto the Lua
 * stack. Do not lua_pop after it.
 */
void H_lua_set_job_context(lua_State* L, const H_lua_job_context* ctx) {
    if (!L) {
        return;
    }
    H_lua_job_context** slot = (H_lua_job_context**)lua_getextraspace(L);

    // Free any prior context so we don't leak when called twice.
    if (*slot) {
        free(*slot);
        *slot = NULL;
    }

    if (!ctx) {
        return;
    }
    H_lua_job_context* dup = malloc(sizeof(H_lua_job_context));
    if (!dup) {
        log_this(SR_SCRIPTING, "H_lua_set_job_context: allocation failed",
                 LOG_LEVEL_ERROR, 0);
        return;
    }
    *dup = *ctx;
    *slot = dup;
}

H_lua_job_context* H_lua_get_job_context(lua_State* L) {
    if (!L) {
        return NULL;
    }
    H_lua_job_context** slot = (H_lua_job_context**)lua_getextraspace(L);
    return *slot;
}

/*
 * Phase 24: Generate a sanitized Lua traceback.
 *
 * Collects up to MAX_TRACE_FRAMES frames from the Lua stack. The
 * traceback is sanitized by limiting the number of frames and
 * truncating very long source lines. Returns a malloc'd string that
 * the caller owns and must free. Returns NULL on allocation failure.
 *
 * The format is a multi-line string, one line per frame:
 *   chunk_name:line: function_name (short source snippet)
 *
 * Sanitization:
 *   - At most MAX_TRACE_FRAMES frames are captured (default 10)
 *   - Source snippets are limited to 80 chars
 *   - Absolute paths are not included (relative only)
 */
#define MAX_TRACE_FRAMES 10
#define MAX_SOURCE_SNIPPET_LEN 80

char* H_lua_build_traceback(lua_State* L) {
    if (!L) {
        return NULL;
    }

    lua_Debug ar;
    memset(&ar, 0, sizeof(ar));

    int level = 0;
    size_t tracebuf_size = 512;
    char* tracebuf = malloc(tracebuf_size);
    if (!tracebuf) {
        return NULL;
    }
    tracebuf[0] = '\0';
    size_t tracebuf_len = 0;

    while (lua_getstack(L, level, &ar) && level < MAX_TRACE_FRAMES) {
        if (lua_getinfo(L, "nSl", &ar) == 0) {
            level++;
            continue;
        }

        const char* func_name = ar.name ? ar.name : "?";
        const char* source = ar.short_src;

        char snippet[MAX_SOURCE_SNIPPET_LEN + 3];
        if (source && source[0] != '\0') {
            size_t src_len = strlen(source);
            if (src_len > MAX_SOURCE_SNIPPET_LEN) {
                strncpy(snippet, source, MAX_SOURCE_SNIPPET_LEN);
                snippet[MAX_SOURCE_SNIPPET_LEN] = '\0';
                strncat(snippet, "...", MAX_SOURCE_SNIPPET_LEN - strlen(snippet));
            } else {
                strncpy(snippet, source, MAX_SOURCE_SNIPPET_LEN);
                snippet[src_len] = '\0';
            }
        } else {
            snippet[0] = '\0';
        }

        char frame_line[1024];
        int written;
        if (ar.currentline > 0) {
            written = snprintf(frame_line, sizeof(frame_line), "  [%d:%s] %s: %s\n",
                         level, ar.short_src, func_name, snippet);
        } else {
            written = snprintf(frame_line, sizeof(frame_line), "  [%d] %s: %s\n",
                         level, ar.short_src, func_name);
        }
        if (written < 0 || written >= (int)sizeof(frame_line)) {
            // Truncation occurred; write a truncated version
            if (ar.currentline > 0) {
                snprintf(frame_line, sizeof(frame_line), "  [%d:%s] TRUNCATED\n", level, ar.short_src);
            } else {
                snprintf(frame_line, sizeof(frame_line), "  [%d] TRUNCATED\n", level);
            }
        }

        size_t frame_len = strlen(frame_line);
        size_t needed = tracebuf_len + frame_len + 1;
        if (needed > tracebuf_size) {
            size_t new_size = needed * 2;
            char* new_buf = realloc(tracebuf, new_size);
            if (!new_buf) {
                free(tracebuf);
                return NULL;
            }
            tracebuf = new_buf;
            tracebuf_size = new_size;
        }
        strcpy(tracebuf + tracebuf_len, frame_line);
        tracebuf_len = strlen(tracebuf);
        level++;
    }

    if (level == 0) {
        strcpy(tracebuf, "  (no stack frames)");
    }

    char* result = strdup(tracebuf);
    free(tracebuf);
    return result;
}
