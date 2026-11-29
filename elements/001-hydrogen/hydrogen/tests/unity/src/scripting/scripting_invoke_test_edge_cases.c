/*
 * Unity Test File: scripting_invoke_test_edge_cases.c
 *
 * Edge conditions for scripting_invoke.c: error/wait name switches, scoreboard
 * status mapping, scripting_invoke_load_source argument validation, hook and
 * database-resolution paths, submit limit overrides, and wait_job corner cases.
 */

/*
 * CHANGELOG
 * 2026-11-28: Created to raise scripting_invoke.c coverage (error-name and
 *             wait-name switches, status mapping, load_source args/hook/no
 *             database/fetch miss, submit no-database + limit overrides,
 *             wait_job without scoreboard and with NULL out_entry)
 */

#include <src/hydrogen.h>
#include <unity.h>

#include <stdlib.h>
#include <string.h>

#include <src/scripting/scripting.h>
#include <src/scripting/scripting_invoke.h>
#include <src/scripting/worker_pool.h>
#include <src/scripting/scoreboard.h>
#include <src/config/config.h>

extern AppConfig* app_config;
static AppConfig edge_cfg;

/* Hooks must be non-static in new tests: declare prototypes. */
char* edge_hook_ok(const char* group, const char* script, int timeout,
                   ScriptingInvokeError* err);
char* edge_hook_null_ok_err(const char* group, const char* script, int timeout,
                            ScriptingInvokeError* err);

void test_error_name_all_cases(void);
void test_wait_result_name_all_cases(void);
void test_wait_result_from_status_mapping(void);
void test_wait_status_is_terminal_matrix(void);
void test_load_source_bad_args(void);
void test_load_source_hook_passthrough(void);
void test_load_source_hook_passthrough_null_err(void);
void test_load_source_no_database(void);
void test_load_source_no_database_null_err_out(void);
void test_load_source_fetch_miss_is_not_found(void);
void test_load_source_fetch_miss_null_err_out(void);
void test_submit_no_database_without_hook(void);
void test_submit_fetch_miss_without_hook(void);
void test_submit_hook_null_with_ok_err_is_not_found(void);
void test_submit_all_limit_overrides(void);
void test_wait_job_without_scoreboard(void);
void test_wait_job_completed_null_out_entry(void);

char* edge_hook_ok(const char* group, const char* script, int timeout,
                   ScriptingInvokeError* err) {
    (void)group;
    (void)script;
    (void)timeout;
    if (err) {
        *err = SCRIPTING_INVOKE_OK;
    }
    return strdup("H.set_result_json({ ok = true })\nreturn 0\n");
}

char* edge_hook_null_ok_err(const char* group, const char* script, int timeout,
                            ScriptingInvokeError* err) {
    (void)group;
    (void)script;
    (void)timeout;
    if (err) {
        *err = SCRIPTING_INVOKE_OK;
    }
    return NULL;
}

void setUp(void) {
    memset(&edge_cfg, 0, sizeof(edge_cfg));
    edge_cfg.scripting.Enabled = true;
    edge_cfg.scripting.WorkerCount = 2;
    app_config = &edge_cfg;
    scripting_invoke_set_load_source_hook(NULL);
    scripting_init_state();
}

void tearDown(void) {
    scripting_invoke_set_load_source_hook(NULL);
    scripting_workers_destroy();
    scripting_cleanup_state();
    scripting_system_shutdown = 0;
    app_config = NULL;
    free(edge_cfg.scripting.DefaultDatabase);
    edge_cfg.scripting.DefaultDatabase = NULL;
}

void test_error_name_all_cases(void) {
    TEST_ASSERT_EQUAL_STRING("ok", scripting_invoke_error_name(SCRIPTING_INVOKE_OK));
    TEST_ASSERT_EQUAL_STRING("scripting_disabled",
        scripting_invoke_error_name(SCRIPTING_INVOKE_ERR_DISABLED));
    TEST_ASSERT_EQUAL_STRING("invalid_script_name",
        scripting_invoke_error_name(SCRIPTING_INVOKE_ERR_INVALID_NAME));
    TEST_ASSERT_EQUAL_STRING("no_database",
        scripting_invoke_error_name(SCRIPTING_INVOKE_ERR_NO_DATABASE));
    TEST_ASSERT_EQUAL_STRING("script_not_found",
        scripting_invoke_error_name(SCRIPTING_INVOKE_ERR_NOT_FOUND));
    TEST_ASSERT_EQUAL_STRING("db_timeout",
        scripting_invoke_error_name(SCRIPTING_INVOKE_ERR_DB_TIMEOUT));
    TEST_ASSERT_EQUAL_STRING("submit_failed",
        scripting_invoke_error_name(SCRIPTING_INVOKE_ERR_SUBMIT_FAILED));
    TEST_ASSERT_EQUAL_STRING("internal_error",
        scripting_invoke_error_name(SCRIPTING_INVOKE_ERR_INTERNAL));
    TEST_ASSERT_EQUAL_STRING("internal_error",
        scripting_invoke_error_name((ScriptingInvokeError)9999));
}

void test_wait_result_name_all_cases(void) {
    TEST_ASSERT_EQUAL_STRING("completed", scripting_wait_result_name(SCRIPTING_WAIT_COMPLETED));
    TEST_ASSERT_EQUAL_STRING("failed", scripting_wait_result_name(SCRIPTING_WAIT_FAILED));
    TEST_ASSERT_EQUAL_STRING("killed", scripting_wait_result_name(SCRIPTING_WAIT_KILLED));
    TEST_ASSERT_EQUAL_STRING("timeout", scripting_wait_result_name(SCRIPTING_WAIT_TIMEOUT));
    TEST_ASSERT_EQUAL_STRING("not_found", scripting_wait_result_name(SCRIPTING_WAIT_NOT_FOUND));
    TEST_ASSERT_EQUAL_STRING("shutdown", scripting_wait_result_name(SCRIPTING_WAIT_SHUTDOWN));
    TEST_ASSERT_EQUAL_STRING("internal_error", scripting_wait_result_name(SCRIPTING_WAIT_INTERNAL));
    TEST_ASSERT_EQUAL_STRING("internal_error",
        scripting_wait_result_name((ScriptingWaitResult)9999));
}

void test_wait_result_from_status_mapping(void) {
    TEST_ASSERT_EQUAL_INT(SCRIPTING_WAIT_COMPLETED,
        scripting_wait_result_from_status(SCOREBOARD_JOB_COMPLETED));
    TEST_ASSERT_EQUAL_INT(SCRIPTING_WAIT_FAILED,
        scripting_wait_result_from_status(SCOREBOARD_JOB_FAILED));
    TEST_ASSERT_EQUAL_INT(SCRIPTING_WAIT_KILLED,
        scripting_wait_result_from_status(SCOREBOARD_JOB_KILLED));
    TEST_ASSERT_EQUAL_INT(SCRIPTING_WAIT_INTERNAL,
        scripting_wait_result_from_status(SCOREBOARD_JOB_PENDING));
    TEST_ASSERT_EQUAL_INT(SCRIPTING_WAIT_INTERNAL,
        scripting_wait_result_from_status(SCOREBOARD_JOB_RUNNING));
    TEST_ASSERT_EQUAL_INT(SCRIPTING_WAIT_INTERNAL,
        scripting_wait_result_from_status((ScoreboardJobStatus)9999));
}

void test_wait_status_is_terminal_matrix(void) {
    TEST_ASSERT_TRUE(scripting_wait_status_is_terminal(SCOREBOARD_JOB_COMPLETED));
    TEST_ASSERT_TRUE(scripting_wait_status_is_terminal(SCOREBOARD_JOB_FAILED));
    TEST_ASSERT_TRUE(scripting_wait_status_is_terminal(SCOREBOARD_JOB_KILLED));
    TEST_ASSERT_FALSE(scripting_wait_status_is_terminal(SCOREBOARD_JOB_PENDING));
    TEST_ASSERT_FALSE(scripting_wait_status_is_terminal(SCOREBOARD_JOB_RUNNING));
}

void test_load_source_bad_args(void) {
    ScriptingInvokeError err = SCRIPTING_INVOKE_OK;
    TEST_ASSERT_NULL(scripting_invoke_load_source(NULL, "Echo", 5, &err));
    TEST_ASSERT_EQUAL_INT(SCRIPTING_INVOKE_ERR_INTERNAL, err);

    err = SCRIPTING_INVOKE_OK;
    TEST_ASSERT_NULL(scripting_invoke_load_source("Api", NULL, 5, &err));
    TEST_ASSERT_EQUAL_INT(SCRIPTING_INVOKE_ERR_INTERNAL, err);

    err = SCRIPTING_INVOKE_OK;
    TEST_ASSERT_NULL(scripting_invoke_load_source("Api", "Echo", 0, &err));
    TEST_ASSERT_EQUAL_INT(SCRIPTING_INVOKE_ERR_INTERNAL, err);

    err = SCRIPTING_INVOKE_OK;
    TEST_ASSERT_NULL(scripting_invoke_load_source("Api", "Echo", -3, &err));
    TEST_ASSERT_EQUAL_INT(SCRIPTING_INVOKE_ERR_INTERNAL, err);

    /* err_out may be NULL on every bad-argument path */
    TEST_ASSERT_NULL(scripting_invoke_load_source(NULL, NULL, 0, NULL));
}

void test_load_source_hook_passthrough(void) {
    scripting_invoke_set_load_source_hook(edge_hook_ok);
    ScriptingInvokeError err = SCRIPTING_INVOKE_ERR_INTERNAL;
    char* src = scripting_invoke_load_source("Api", "Echo", 5, &err);
    TEST_ASSERT_NOT_NULL(src);
    TEST_ASSERT_EQUAL_INT(SCRIPTING_INVOKE_OK, err);
    TEST_ASSERT_NOT_NULL(strstr(src, "set_result_json"));
    free(src);
}

void test_load_source_hook_passthrough_null_err(void) {
    scripting_invoke_set_load_source_hook(edge_hook_ok);
    char* src = scripting_invoke_load_source("Api", "Echo", 5, NULL);
    TEST_ASSERT_NOT_NULL(src);
    free(src);
}

void test_load_source_no_database(void) {
    /* No DefaultDatabase and zero configured databases: cannot resolve */
    ScriptingInvokeError err = SCRIPTING_INVOKE_OK;
    TEST_ASSERT_NULL(scripting_invoke_load_source("Api", "Echo", 5, &err));
    TEST_ASSERT_EQUAL_INT(SCRIPTING_INVOKE_ERR_NO_DATABASE, err);
}

void test_load_source_no_database_null_err_out(void) {
    TEST_ASSERT_NULL(scripting_invoke_load_source("Api", "Echo", 5, NULL));
}

void test_load_source_fetch_miss_is_not_found(void) {
    /* Database resolves but has no queue: fetch fails, reported as not_found */
    edge_cfg.scripting.DefaultDatabase = strdup("NoSuchDatabase");
    TEST_ASSERT_NOT_NULL(edge_cfg.scripting.DefaultDatabase);
    ScriptingInvokeError err = SCRIPTING_INVOKE_OK;
    TEST_ASSERT_NULL(scripting_invoke_load_source("Api", "Echo", 1, &err));
    TEST_ASSERT_EQUAL_INT(SCRIPTING_INVOKE_ERR_NOT_FOUND, err);
}

void test_load_source_fetch_miss_null_err_out(void) {
    edge_cfg.scripting.DefaultDatabase = strdup("NoSuchDatabase");
    TEST_ASSERT_NOT_NULL(edge_cfg.scripting.DefaultDatabase);
    TEST_ASSERT_NULL(scripting_invoke_load_source("Api", "Echo", 1, NULL));
}

void test_submit_no_database_without_hook(void) {
    TEST_ASSERT_TRUE(scripting_workers_init(1));
    char* id = NULL;
    TEST_ASSERT_EQUAL_INT(SCRIPTING_INVOKE_ERR_NO_DATABASE,
        scripting_submit_job_from_db("Api.Echo", NULL, NULL, 1, &id));
    TEST_ASSERT_NULL(id);
}

void test_submit_fetch_miss_without_hook(void) {
    TEST_ASSERT_TRUE(scripting_workers_init(1));
    edge_cfg.scripting.DefaultDatabase = strdup("NoSuchDatabase");
    TEST_ASSERT_NOT_NULL(edge_cfg.scripting.DefaultDatabase);
    char* id = NULL;
    TEST_ASSERT_EQUAL_INT(SCRIPTING_INVOKE_ERR_NOT_FOUND,
        scripting_submit_job_from_db("Api.Echo", NULL, NULL, 1, &id));
    TEST_ASSERT_NULL(id);
}

void test_submit_hook_null_with_ok_err_is_not_found(void) {
    TEST_ASSERT_TRUE(scripting_workers_init(1));
    scripting_invoke_set_load_source_hook(edge_hook_null_ok_err);
    char* id = NULL;
    TEST_ASSERT_EQUAL_INT(SCRIPTING_INVOKE_ERR_NOT_FOUND,
        scripting_submit_job_from_db("Api.Echo", NULL, NULL, 1, &id));
    TEST_ASSERT_NULL(id);
}

void test_submit_all_limit_overrides(void) {
    TEST_ASSERT_TRUE(scripting_workers_init(1));
    scripting_invoke_set_load_source_hook(edge_hook_ok);
    ScoreboardJobLimits lim;
    memset(&lim, 0, sizeof(lim));
    lim.instruction_hook_interval = 5000;
    lim.memory_soft_limit_kb = 2048;
    lim.memory_hard_limit_kb = 4096;
    lim.max_runtime_seconds = 20;
    lim.enforce_limits = true;
    char* id = NULL;
    TEST_ASSERT_EQUAL_INT(SCRIPTING_INVOKE_OK,
        scripting_submit_job_from_db("Api.Echo", "{}", &lim, 5, &id));
    TEST_ASSERT_NOT_NULL(id);

    ScoreboardEntry* e = NULL;
    TEST_ASSERT_EQUAL_INT(SCRIPTING_WAIT_COMPLETED, scripting_wait_job(id, 10, &e));
    TEST_ASSERT_NOT_NULL(e);
    scoreboard_entry_free(e);
    free(id);
}

void test_wait_job_without_scoreboard(void) {
    ScoreboardEntry* e = (ScoreboardEntry*)0x1;
    struct Scoreboard* saved = scripting_scoreboard;
    scripting_scoreboard = NULL;
    TEST_ASSERT_EQUAL_INT(SCRIPTING_WAIT_INTERNAL, scripting_wait_job("job-1", 1, &e));
    scripting_scoreboard = saved;
    TEST_ASSERT_NULL(e);
}

void test_wait_job_completed_null_out_entry(void) {
    TEST_ASSERT_TRUE(scripting_workers_init(1));
    scripting_invoke_set_load_source_hook(edge_hook_ok);
    char* id = NULL;
    TEST_ASSERT_EQUAL_INT(SCRIPTING_INVOKE_OK,
        scripting_submit_job_from_db("Api.Echo", NULL, NULL, 5, &id));
    TEST_ASSERT_NOT_NULL(id);
    TEST_ASSERT_EQUAL_INT(SCRIPTING_WAIT_COMPLETED, scripting_wait_job(id, 10, NULL));
    free(id);
}

int main(void) {
    UNITY_BEGIN();

    RUN_TEST(test_error_name_all_cases);
    RUN_TEST(test_wait_result_name_all_cases);
    RUN_TEST(test_wait_result_from_status_mapping);
    RUN_TEST(test_wait_status_is_terminal_matrix);
    RUN_TEST(test_load_source_bad_args);
    RUN_TEST(test_load_source_hook_passthrough);
    RUN_TEST(test_load_source_hook_passthrough_null_err);
    RUN_TEST(test_load_source_no_database);
    RUN_TEST(test_load_source_no_database_null_err_out);
    RUN_TEST(test_load_source_fetch_miss_is_not_found);
    RUN_TEST(test_load_source_fetch_miss_null_err_out);
    RUN_TEST(test_submit_no_database_without_hook);
    RUN_TEST(test_submit_fetch_miss_without_hook);
    RUN_TEST(test_submit_hook_null_with_ok_err_is_not_found);
    RUN_TEST(test_submit_all_limit_overrides);
    RUN_TEST(test_wait_job_without_scoreboard);
    RUN_TEST(test_wait_job_completed_null_out_entry);

    return UNITY_END();
}
