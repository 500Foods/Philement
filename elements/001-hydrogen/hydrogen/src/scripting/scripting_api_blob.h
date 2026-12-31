/*
 * Lua H.blob.
 *
 * Installed only when scripts.options lists at least one store.
 * The database is the host-injected JWT claim, snapshotted into the
 * registry so a later write to params cannot retarget the row.
 */

#ifndef HYDROGEN_SCRIPTING_API_BLOB_H
#define HYDROGEN_SCRIPTING_API_BLOB_H

#include <lua.h>
#include <jansson.h>

#include "lua_context.h"
#include <src/blob/blob.h>

#define H_LUA_BLOB_DATABASE_MAX 256

typedef struct HLuaBlobMem {
    const char *data;
    size_t len;
    size_t off;
} HLuaBlobMem;

void H_lua_install_blob(lua_State *L, const H_LuaScriptOptions *opt);
void H_lua_blob_snapshot_database(lua_State *L, const json_t *root);
int H_lua_blob_probe(lua_State *L);
int H_lua_blob_put(lua_State *L);
int H_lua_blob_get(lua_State *L);
int H_lua_blob_info(lua_State *L);
int H_lua_blob_usage(lua_State *L);
int H_lua_blob_mint_upload_token(lua_State *L);
int H_lua_blob_fetch(lua_State *L);
bool H_lua_blob_opt_int(lua_State *L, int table, const char *field, int *out);
bool H_lua_blob_opt_bool(lua_State *L, int table, const char *field, int *out);
bool H_lua_blob_opt_text(lua_State *L, int table, const char *field, char *dst,
                         size_t dst_len, bool *present);
const char *H_lua_blob_status_text(BlobStatus status);
ssize_t H_lua_blob_mem_read(void *user, void *buf, size_t len);
int H_lua_blob_fail(lua_State *L, const char *message);
int H_lua_blob_fail3(lua_State *L, const char *code, const char *detail);
bool H_lua_blob_store_allowed(lua_State *L, const char *store_name);
bool H_lua_blob_copy_database(lua_State *L, char *dst, size_t dst_len,
                              const char **reason);
bool H_lua_blob_copy_stack_string(lua_State *L, int index, char *dst,
                                  size_t dst_len);
bool H_lua_blob_resolve(lua_State *L, const char *store_name, size_t *index,
                        const BlobStoreConfig **store, char *database,
                        size_t database_len, const char **reason);
bool H_lua_blob_select_cell(const lua_State *L, const char *store_name,
                            char *database, size_t database_len,
                            int32_t *cell, const char **reason);
bool H_lua_blob_take_byte_len(lua_State *L, int index, int *out,
                              const char **reason);
void H_lua_blob_push_record(lua_State *L, const BlobResult *result,
                            bool with_created);

#endif /* HYDROGEN_SCRIPTING_API_BLOB_H */
