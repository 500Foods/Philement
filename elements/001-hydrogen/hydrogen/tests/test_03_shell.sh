#!/usr/bin/env bash

# Test: Shell Environment Variables
# Tests environment variables used in the Hydrogen project
# Validates that required and optional environment variables are properly configured

# CHANGELOG
# 1.4.10 - 2026-12-25 - Whitelist the Test 75 CORS proxy shell names
# 1.4.9 - 2026-12-15 - Whitelist the Test 74 blob shell names
# 1.4.8 - 2026-11-09 - HYDROGEN_ENGINES range note covers 30-73
# 1.4.7 - 2026-10-30 - CONDUIT_* readiness timeouts are read in conduit_server.sh
# 1.4.6 - 2026-09-21 - Added FIREBIRD_DB_USER and FIREBIRD_DB_PASS env vars (Test 37, 40)
# 1.4.5 - 2026-09-19 - Added FIREBIRD_SYSDBA_PASSWORD and FIREBIRD_DB_PATH env vars (Test 37, 40)
# 1.4.4 - 2026-09-12 - Whitelist TERMINAL_WS_HELPERS_* and remaining Test 26 lib globals
# 1.4.3 - 2026-08-27 - Whitelist MCP_HELPERS_* from tests/lib/mcp_helpers.sh
# 1.4.2 - 2026-08-20 - Add PROFILE_START_CLOCK from profile_test_suite.sh
# 1.4.1 - 2026-08-20 - Refresh profile_test_suite.sh names in ENV_WHITELIST
# 1.4.0 - 2026-08-20 - Sanitize Found-at snippets so printf \n cannot leak extra log
#                      lines; print a copy/paste ENV_WHITELIST block after the table
# 1.3.0 - 2026-07-02 - Added Test 43 scripting helper vars to the ENV_VARS allow-list
# 1.2.0 - 2026-06-21 - Added a bunch for Test 41/42 - new tests
# 1.1.0 - 2026-01-08 - Added HYDROGEN_SCHEMA which is used directly by hydrogen to valdate its schema
# 1.0.0 - 2025-12-06 - Initial version - Environment variable validation for shell configuration

# Check for required HYDROGEN_ROOT environment variable
if [[ -z "${HYDROGEN_ROOT:-}" ]]; then
    echo "❌ Error: HYDROGEN_ROOT environment variable" 
    echo "Please set HYDROGEN_ROOT to the Hydrogen project's root directory"
    exit 1
fi                         

# Check for required HELIUM_ROOT environment variable
if [[ -z "${HELIUM_ROOT:-}" ]]; then
    echo "❌ Error: HELIUM_ROOT environment variable"
    echo "Please set HELIUM_ROOT to the Helium project root directory"
    exit 1
fi

set -euo pipefail

# Test configuration
TEST_NAME="Shell Variables"
TEST_ABBR="ZSH"
TEST_NUMBER="03"
TEST_COUNTER=0
TEST_VERSION="1.4.10"

# shellcheck source=tests/lib/framework.sh # Reference framework directly
[[ -n "${FRAMEWORK_GUARD:-}" ]] || source "${HYDROGEN_ROOT}/tests/lib/framework.sh"
setup_test_environment

# Source the get_vars.sh script for shared variable extraction functions
# shellcheck disable=SC1091 # Can't resolve path statically
source "${HYDROGEN_ROOT}/tests/lib/get_vars.sh"

# Whitelist of environment variables to ignore (handled by framework or used by scripts internally)
declare -a ENV_WHITELIST=(
    # Commands
    "ECHO" "PRINTF" "DATE" "MKDIR" "RM" "GREP" "FIND" "MD5SUM" "LANG"
    "STAT" "SED" "AWK" "CUT" "TR" "WC" "BASENAME" "DIRNAME" "OH" "JQ"
    "NC" "XARGS" "NPROC" "SORT" "UNIQ" "HEAD" "TAIL" "TABLES" "HOME" "RANDOM"
    "REALPATH" "PWD" "DEBUG" "STRACE" "GIT" "CURL" "TAR" "TIMEOUT" "MUTT_CMD"
    # Common directory variables
    "BUILD_DIR" "LIB_DIR" "DIAGS_DIR" "DIAG_TEST_DIR" "PROJECT_DIR" "TEST_DIR"  "CONFIG_DIR"   
    "LOGS_DIR" "HYDROGEN_BIN" "HYDROGEN_BIN_BASE" "RESULTS_DIR" "SCRIPT_DIR" "WEBROOT"
    # First found in tests/lib/framework.sh
    "EPOCHREALTIME" "FRAMEWORK_NAME" "FRAMEWORK_VERSION" "LOG_OUTPUT_NAME" "LOG_OUTPUT_VERSION"  
    "TESTS_DIR" "TEST_ABBR" "TEST_COUNTER" "TEST_NAME" "TEST_NUMBER" "TEST_START_TIME" "TEST_VERSION"
    "TIMESTAMP" "CURRENT_TEST_NUMBER"
    # First found in tests/lib/log_ouptput.sh
    "COLLECT_OUTPUT_MODE" "DATA_COLOR" "DATA_ICON" "EXEC_COLOR" "EXEC_ICON" "FAIL_COLOR" "FAIL_ICON"
    "INFO_COLOR" "INFO_ICON" "OUTPUT_COLLECTION" "PASS_COLOR" "PASS_ICON" "TAB_DATA_FOOTER" "TAB_DATA_HEADER"     
    "TAB_LAYOUT_FOOTER" "TAB_LAYOUT_HEADER" "TEST_COLOR" "TEST_FAILED_COUNT" "TEST_ICON" "TEST_PASSED_COUNT"
    "WARN_COLOR" "WARN_ICON" "MARKER" "MARKERLENGTH"
    # First found in tests/lib/env_utils.sh
    "ENV_UTILS_NAME" "ENV_UTILS_VERSION" 
    # First found in tests/lib/file_utils.sh
    "FILE_UTILS_NAME" "FILE_UTILS_VERSION"  
    # First found in tests/lib/network_utils.sh
    "NETWORK_UTILS_NAME" "NETWORK_UTILS_VERSION"     
    # First found in tests/lib/get_vars.sh
    "ALL_VARS" "SEARCH_JSON" "SEARCH_SHELL" "TARGET_PATH" "VARIABLE" 
    # First found in tests/lib/lifecycle.sh
    "LIFECYCLE_NAME" "LIFECYCLE_VERSION" "LOG_PREFIX" "HYDROGEN_OWNED_PIDS_FILE" "BASHPID"
    # First found in tests/lib/cloc.sh
    "CLOC" "CLOC_NAME" "CLOC_VERSION" "DATE" "FRAMEWORK_GUARD"  
    "TIMESTAMP_DISPLAY" 
    # First found in tests/lib/cloc_tables.sh
    "CLOC_DATA" "CLOC_OUTPUT"
    # First found in tests/lib/coverage.sh
    "BLACKBOX_COVERAGE_FILE" "COMBINED_COVERAGE_FILE" "CORES" "COVERAGE_NAME" "COVERAGE_VERSION" 
    "OVERLAP_COVERAGE_FILE" "UNITY_COVERAGE_FILE"                                                
    # First found in tests/lib/coverage_table.sh
    "BLACKBOX_COVS" "CACHE_DIR" "COVERAGE_TABLE_NAME" "COVERAGE_TABLE_VERSION" 
    "UNITY_COVERAGE_FILE" "UNITY_COVS" 
    # First found in tests/lib/coverage-combined.sh
    "COVERAGE_COMBINED_NAME" "COVERAGE_COMBINED_VERSION" "COVERAGE_COMMON_GUARD"    
    # First found in tests/lib/coverage-common.sh
    "IGNORE_PATTERNS_LOADED" "SOURCE_FILE_CACHE_LOADED" "COVERAGE_COMMON_NAME" "COVERAGE_COMMON_VERSION"
    # First found in tests/lib/get_diagram.sh
    "AFTER_DATA" "BASE64_CLEAN" "BASE64_CONTENT" "BASE64_LENGTH" "BASE64_TEST" "BEFORE_DATA"
    "CLEAN_LENGTH" "COMBINED_JSON" "DECODED_DATA" "DECODE_STATUS" "DECOMPRESSED_SIZE"
    "DECOMPRESS_STATUS" "DESIGN" "DESIGN_DIR" "ENGINE" "ESCAPED_ALREADY" "HAS_BROTLI" "HELIUM_DIR"
    "JSON_DATA" "JSON_INGEST_END" "JSON_INGEST_START" "METADATA" "METADATA_JSON" "METADATA_LINE"     
    "METADATA_TMP" "MIGRATION" "MIGRATION_FILE" "PREFIX" "RAW_BLOCK" "SQL_OUTPUT" "SVG_OUTPUT"
    "TEMP_AFTER_JSON" "TEMP_BEFORE_JSON" 
    # First found in tests/lib/github-sitemap.sh
    "APPVERSION" "HELP" "IGNORE_FILE" "IGNORE_PATTERNS_SERIALIZED" "INPUT_FILE"     
    "NOREPORT" "QUIET" "TABLE_THEME"     
    # First found in tests/profile_test_suite.sh
    "ALIAS_FILE" "AWK_BIN" "CATALOG_FILE" "DATA" "DATE_BIN" "DEFAULT_SCRIPT" "ERROR_LOG"
    "FMT_C" "FMT_OTHER" "FMT_OTHER2" "FMT_TOTAL" "FOOTER_TEXT" "GREP_BIN" "JQ_BIN" "LAYOUT"
    "MONO" "OTHER_COUNT" "OTHER_FILE" "OTHER_LABEL" "PROFILE_DURATION" "PROFILE_DURATION_S"
    "PROFILE_END_HUMAN" "PROFILE_START_CLOCK" "PROFILE_START_HUMAN" "PROFILE_TIMEOUT" "RESIDUAL" "RUN_DATE_TAG"
    "RUN_SCRIPT" "SCRIPT_VERSION" "SKIP_EMAIL" "STRACE_BIN" "STRACE_STATUS" "STRACE_TIMED_OUT"
    "SUMMARY_OUT" "TABLES_BIN" "TALLY_FILE" "TEST_SCRIPT" "TIMEOUT_BIN" "TMPDIR_PROFILE"
    "TOTAL_EXEC" "TRACE_OUT"    
    # First found in tests/test_00_all.sh
    "BLACKBOX_COVERAGE" "BUILD_NUMBER" "CACHE_CMD_DIR" "COMBINED_COVERAGE" "COVERAGE" "END_TIME"
    "OVERALL_EXIT_CODE" "PATH" "SCRIPT_SCALE" "SEQUENTIAL_MODE" "SKIP_TESTS" "START_TIME"
    "TOTAL_ELAPSED" "TOTAL_ELAPSED_FORMATTED" "TOTAL_FAILED" "TOTAL_PASSED" "TOTAL_RUNNING_TIME"
    "TOTAL_RUNNING_TIME_FORMATTED" "TOTAL_TESTS" "UNITY_COVERAGE" "UNITY_FAILURES_FILE" "VERSION_FULL" 
    # First found in tests/test_01_compilation.sh
    "BUILD_TIMESTAMP_FILE" "CMAKE_CONFIG_STAMP" "CMAKE_DIR" "EXIT_CODE" "PAYLOAD_DIR"     
    "SRC_DIR" "UNITY_SRC_DIR" 
    # First found in tests/test_03_shell.sh
    "ALL_FOUND_VARS" "CONFIG_VARS" "EXTRAS_VARS" "SCRIPT_VARS" "PAYLOAD_VARS" "WHITELIST_COUNT"
    "RELATIVE_LINK_COUNT" "UNDOCUMENTED_VARS"
    # First found in tests/test_04/check_links.sh
    "ISSUES_FOUND" "MARKDOWN_CHECK" "MISSING_LINKS_COUNT" "ORPHANED_FILES_COUNT" "SITEMAP"     
    "SITEMAP_EXIT_CODE" "TARGET_README" "TOTAL_EXTRACTED_ISSUES" "TOTAL_LINKS" 
    # First found in tests/test_10_unity.sh
    "CACHE_HITS" "CACHE_MISSES" "LONG_RUNNING" "SECONDS" "TEST_TIMEOUT" "TOTAL_LONG_RUNNING"     
    "TOTAL_UNITY_PASSED" "TOTAL_UNITY_TESTS" "UNITY_BUILD_DIR" "UNITY_CACHE_DIR"    
    "UNITY_CACHE_FILE" "UNITY_FAILURES_FILE" 
    # First found in tests/test_11_leaks_like_a_sieve.sh
    "DEBUG_BUILD" "DIRECT_LEAKS" "HYDROGEN_PID" "INDIRECT_LEAKS" "LEAK_REPORT" "LEAK_SUMMARY"     
    "SERVER_LOG" "STARTUP_TIMEOUT" "ELAPSED"
    # First found in tests/test_12_env_variables.sh
    "SHUTDOWN_ACTIVITY_TIMEOUT" "SHUTDOWN_TIMEOUT" "LOG_FILE"
    # First found in tests/test_13_crash_handler.sh
    "CORE_FILE_RESULT" "CORE_LIMIT" "CORE_PATTERN" "CRASH_LOG_RESULT" "CRASH_TIMEOUT" "DEBUG_SYMBOL_RESULT"     
    "GDB_ANALYSIS_RESULT" "MAX_JOBS" "ORCHESTRATION"    
    # First found in tests/test_15_json_error_handling.sh
    "ERROR_OUTPUT"  
    # First found in tests/test_16_shutdown.sh
    "MIN_CONFIG"
    # First found in tests/test_17_startup_shutdown.sh
    "LOG_MIN" "LOG_MAX" "MAX_CONFIG"
    "MOCK_VL_LOG" "MOCK_VL_PID" "MOCK_VL_PORT" "MOCK_VL_RECEIPT" "MOCK_VL_SCRIPT"
    # First found in tests/test_18_signals.sh
    "RESTART_COUNT" "SIGNAL_TIMEOUT" "TEST_CONFIG_BASE" "TEST_CONFIG"
    # First found in tests/test_19_socket_rebind.sh
    "BASE_URL" "CONFIG_FILE" "FIRST_LOG" "FIRST_PID" "PORT" "SECOND_LOG" "SECOND_PID" 
    # First found in tests/test_22_swagger.sh
    "CUSTOM_HEADERS_TEST_RESULT" "SWAGGER_JSON_PROXY1_RESULT" "SWAGGER_JSON_PROXY2_RESULT" 
    "SWAGGER_JSON_PROXY3_RESULT" "SWAGGER_JSON_PROXY4_RESULT" "BR_DECOMPRESS_TEST_RESULT"
    # First found in tests/test_48_mdns.sh
    "BASH_COMMAND"                     
    "DUP_CONFIG_FILE" "DUP_LOG" "HYDROGEN_DUP_PID" "MDNS_TEST_HELPERS_NAME"
    "MDNS_TEST_HELPERS_VERSION"
    # First found in tests/test_26_terminal.sh / tests/lib/terminal_utils.sh / tests/lib/terminal_ws_helpers.sh
    "TERMINAL_LOGIN_JWT" "TERMINAL_WS_KEY" "TERMINAL_WS_URL" "TERMINAL_WS_PROTOCOL"
    "RESOLVED_WS_KEY" "RESOLVED_WS_PROTOCOL" "RESOLVED_WS_URL"
    "SQLITE_ISOLATION_CONFIG" "SQLITE_ISOLATION_WORK_DIR" "TERMINAL_KEY"
    "TERMINAL_UTILS_GUARD" "TERMINAL_UTILS_NAME" "TERMINAL_UTILS_VERSION"
    "TERMINAL_WS_HELPERS_GUARD" "TERMINAL_WS_HELPERS_NAME" "TERMINAL_WS_HELPERS_VERSION"     
    # First found in tests/test_27_reporting_image_scale.sh
    "CURL_MAX_TIME" "FAIL_COUNT" "IMAGES_DIR" "PASS_COUNT" "RESULT_DIR" "TOTAL_COUNT"
    # First found in tests/test_74_blob.sh
    "BLOB_ROOT" "CONFIG_EMPTY" "CONFIG_TEMPLATE" "CONFIG_WRITER"
    "HYDROGEN_TEST_BLOB_KEY" "PNG_FILE" "PNG_HEX" "PNG_SIZE"
    "SQLITE_COPY" "THREEMF_FILE" "THREEMF_HEX" "THREEMF_SIZE"
    # First found in tests/test_75_cors_proxy.sh
    "CORS_MAX_BYTES" "FA_ICON_URL" "FA_SVG_URL"
    # First found in tests/test_31_migration.sh
    "SHARED_DATABASE" "SHARED_DIR"
    # First found in tests/test_40_auth.sh
    "MIGRATION_TIMEOUT"                        
    # First found in tests/test_41_exercise_asan.sh / test_44_exercise_native.sh / lib/exercise_helpers.sh
    "API_PREFIX" "CONNS" "DB_COUNT" "EXERCISE_LOG_SUFFIX" "FAILED_REQUESTS" "FDS" "FINAL_API" 
    "FINAL_BYTES_IN" "FINAL_BYTES_OUT" "FINAL_CONNS" "FINAL_FS" "FINAL_METRICS" "FINAL_POST"
    "FINAL_QUERIES" "FINAL_REQUESTS" "FINAL_RSS" "FINAL_RSS_MB" "FIRST_HALF_GROWHT_KB"
    "INITIAL_CONNS" "INITIAL_FS" "INITIAL_METRICS" "INITIAL_QUERIES" "INITIAL_RSS" 
    "INITIAL_RSS_MB" "LEAK_THRESHOLD_KB_PER_REQ" "METRICS" "METRICS_DELAY" "METRICS_LOG"
    "MIDPOINT_REQUEST" "MIDPOINT_RSS" "PROMETHEUS_URL" "QUERIES" "QUERY_COUNT"
    "REQUESTS_TOTAL" "REQUESTS_COUNT" "RESULT_FILE" "RSS" "RSS_DELTA" "RSS_GROWTH" 
    "RSS_GROWTH_KB" "RSS_GROWTH_MB" "RSS_MB" "SECOND_HALF_GROWTH_BYTES" "SECOND_HALF_GROWTH_KB"
    "SECOND_HALF_REQUESTS" "SNAPSHOT_INTERNAL" "STEADY_GROWTH_PER_REQ_KB" "TOTAL_REQUESTS"
    "FINAL_FDS" "FIRST_HALF_GROWTH_KB" "GROWTH_PER_100" "INITIAL_REQUESTS"
    "ORIGINAL_HYDROGEN_BIN" "CONCURRENCY" "DB_ENABLED" "DB_LIST" "LAST_SNAPSHOT_AT"
    "EXERCISE_ASAN_CONCURRENCY" "ASAN_CONCURRENCY" "EXERCISE_NATIVE_CONCURRENCY" "NATIVE_CONCURRENCY"
    "REQUEST_COUNT" "SNAPSHOT_INTERVAL" "INITIAL_FDS" "HYDROGEN_LOG_LEVEL"
    "ASAN_EXERCISE_LOG" "ASAN_HYDROGEN_BIN" "ASAN_LOG_CANDIDATE" "ASAN_MODE" "ASAN_OPTIONS"
    "API_CTX" "DB_CONNS_CLOSED" "DB_CONNS_CREATED" "IN_FLIGHT" "NAC" "NATIVE_METRICS" 
    "NATIVE_MIDPOINT_REQUEST" "NATIVE_PID" "NATIVE_RESULT" "NATIVE_SNAPSHOT_INTERVAL"
    "NATIVE_SUFFIX" "NATIVE_TOTAL_REQUESTS" "NCL" "ND" "NDC" "NF" "NFH" "NFN" "NF_F" 
    "NF_MB" "NF_Q" "NF_RSS" "NG_MB" "NI" "NM" "NP" "NPE" "NPH" "NPM" "NQ" "NR" "NRT" 
    "NR_MB" "NSG" "NSH" "NSK" "N_CNT" "N_INIT" "N_INIT_F" "N_INIT_MB" "N_INIT_Q"
    "N_INIT_RSS" "N_MID" "PREP_CACHE" "PREP_EVICT" "PREP_HITS" "PREP_MISSES" "RELEASE_BIN" 
    "SAVED_HYDROGEN_BIN" "NATIVE_GROWTH_DISPLAY" "NATIVE_STEADY_BYTES_PER_REQ" "NSB" 
    "SCRAPE_CURL_TIMEOUT" "SCRAPE_MAX_ATTEMPTS" "SCRAPE_RETRY_DELAY" "NCONN" "N_CONSEC_FAILS" 
    "N_LAST_GOOD_CNT" "N_LAST_GOOD_RSS" "N_MAX_CONSEC_FAILS" "N_RESPONSIVE_NOTE" "N_SERVER_DIED" 
    "N_SNAPSHOTS_FAIL" "N_SNAPSHOTS_OK" "N_LAST_SNAPSHOT_AT" "STEADY_BYTES_PER_REQ" "GROWTH_DISPLAY"
    "EXERCISE_HELPERS_GUARD" "EXERCISE_HELPERS_NAME" "EXERCISE_HELPERS_VERSION" 
    "EXERCISE_NATIVE_BIN" "NATIVE_BIN_LABEL"
    # First found in tests/test_42_oidc_rp.sh
    "PROVISION_BASE_URL" "PROVISION_DEADLINE" "PROVISION_HYDROGEN_PID" "PROVISION_LOG_OFFSET" "PROVISION_NOW"
    "PROVISION_PID_VAR" "PROVISION_PORT" "SUB_BASE_URL" "SUB_HYDROGEN_PID" "SUB_LOG_OFFSET" "SUB_PID_VAR" "SUB_PORT"
    "CONFIG_PATH_DEFAULT" "CONFIG_PATH_EMAIL" "OIDC_RP_LAST_JWT"
    "CONFIG_PATH_ENABLED" "CONFIG_PATH_FULL" "CONFIG_PATH_PROVISION" "CONFIG_PATH_PROVISION_BLOCKED" "CONFIG_PATH_ROLES_IDP"
    "CONFIG_PATH_ROLES_MERGE" "CONFIG_PATH_SUB" "DEMO_SQLITE" "EMAIL_BASE_URL" "EMAIL_DEADLINE" "EMAIL_HYDROGEN_PID"
    "EMAIL_LOG_OFFSET" "EMAIL_NOW" "EMAIL_PID_VAR" "EMAIL_PORT" "ENABLED_BASE_URL" "ENABLED_HYDROGEN_PID" "ENABLED_PID_VAR"
    "ENABLED_PORT" "FULL_BASE_URL" "FULL_DEMO_SQLITE" "FULL_HYDROGEN_PID" "FULL_MOCK_ISSUER" "FULL_MOCK_SUBJECT"
    "FULL_PID_VAR" "FULL_PORT" "HYDROGEN_PID_VAR" "MIGRATION_DEADLINE" "MIGRATION_NOW" "MOCK_EMAIL" "MOCK_ISSUER" 
    "BLOCKED_BASE_URL" "BLOCKED_DEADLINE" "BLOCKED_HYDROGEN_PID" "BLOCKED_LOG_OFFSET" "BLOCKED_NOW" "BLOCKED_PID_VAR" "BLOCKED_PORT"
    "NAK_DEMO_SQLITE" "NAK_MOCK_ISSUER" "NAK_MOCK_SUBJECT"
    # First found in tests/test_43_scripting.sh (and tests/lib/scripting_helpers.sh)
    "SCRIPTING_HELPERS_NAME" "SCRIPTING_HELPERS_VERSION" "SCRIPTING_HELPERS_GUARD"
    "SCRIPTING_FAIL_MARKERS" "SCRIPTING_TEST_CONFIGS" "TICK_SETTLE_SECONDS"
    # First found in tests/test_44 (and tests/lib/heapmon.sh)
    "HEAPMON_ACTIVE" "HEAPMON_CTL" "HEAPMON_LIB_NAME" "HEAPMON_LIB_VERSION" "HEAPMON_NAME"
    "HEAPMON_REAL_BIN" "HEAPMON_REPORT_FILE" "LD_PRELOAD"
    # First found in tests/45_oidc_idp.sh
    "ACCESS_TOKEN" "AUTH_CODE" "CLIENT_ID" "CONFIG_DISABLED" "CONFIG_ENABLED" "DEMO_USER_NAME" "DEMO_USER_PASS" "ID_TOKEN" "NONCE" 
    "OIDC_IDP_AUTH_CODE" "OIDC_IDP_CODE_CHALLENGE" "OIDC_IDP_CODE_VERIFIER" "OIDC_IDP_STATE_OUT"
    "PORT_DIS" "PORT_EN" "REDIRECT_URI" "REFRESH_TOKEN"
    # First found in tests/test_46_conduit_script.sh
    "HTTP_TIMEOUT"                                  
    # First found in tests/test_47_mcp.sh
    "DISABLED_CONFIG" "MCP_HELPERS_GUARD" "MCP_HELPERS_NAME" "MCP_HELPERS_VERSION"
    # First found in tests/test_51_conduit.sh
    "CONDUIT_CONFIG_FILE" "CONDUIT_DESCRIPTION" "CONDUIT_ENGINE_NAME" "CONDUIT_LOG_SUFFIX"
    # First found in tests/test_57_mailrelay_outbound.sh
    "CONFIG_PLAIN" "CONFIG_TLS" "MAILRELAY_MAILVAL_CERT" "MAILVAL_BIN" "MAILVAL_CERT" "MAILVAL_DIR" "MAILVAL_KEY"
    "PLAINTEXT_PORT" "TLS_PORT" "CONFIG_RETRY"
    # First found in tests/test_58_mailrelay_api.sh
    "BASELINE_SQLITE" "CAPTURE_TIMEOUT" "GLOBAL_RESULT_FILE" "HTTP_READY_TIMEOUT" 
    "HYDROGEN_MAILADMIN_NAME" "HYDROGEN_MAILADMIN_PASS" "MAILVAL_READY_TIMEOUT" "READY_TIMEOUT"
    "OTP_MAILVAL_PORT" "OTP_PURPOSE" "OTP_RECIPIENT" "OTP_WEB_PORT" "RETRY_PORT"
    "IDEMPOTENCY_SETTLE" "LIFECYCLE_CAPTURE_TIMEOUT" "LIFECYCLE_SETTLE" "MAILRELAY_API_HELPERS_NAME"
    "MAILRELAY_API_HELPERS_VERSION"    
    # First found in tests/test_59_auth_chat.sh
    "BASE_CONFIG" "CONFIG_TEMP" "HYDROGEN_LOG" "JWT_TOKEN" "MOCK_LLM_LOG" "MOCK_LLM_PID" "MOCK_LLM_PORT" 
    "MOCK_LLM_SCRIPT" "MOCK_URL" "RESP_DIR" "SQLITE_TEMP" "TEST_RESULT" "VALID_ENGINE" "WEB_PORT" "MEDIA_HASH" 
    "MEDIA_OUT" "MEDIA_REF" "STREAM_MSG" "STREAM_OUT" "WS_PORT" "DONE_MSG" "DONE_OUT" "ERR_MSG" "ERR_OUT" 
    "CHAT_CACHE_DIR" "CHAT_CACHE_TEMP" "HB_OUT" "CHAT_JWT_TOKEN" "NO_CHAT_JWT_TOKEN" "CHAT_JWT_SUB1" "CHAT_JWT_SUB2"
    "CHAT_JWT_TOKEN2" "CHAT_JWT_TOKEN3" "CHAT_JWT_OK" "CHAT_JWT_SSE"
    # First found in tests/test_60_performance.sh                         
    "PERF_CONFIG_FILE" "PERF_DESCRIPTION" "PERF_ITERATIONS" "PERF_LOG_SUFFIX" "PERF_MEASURED_COUNT"
    # First found in tests/text_61_mail_relay_inbound.sh
    "INBOUND_PORT" "MAILDATA_DIR" "MAILVAL_LOG" "SINK_PORT" "SMTP_INJECT_LOG"    
    # First found in tests/test_62_nats.sh
   "A_LOG" "BAD_LOG" "B_LOG" "COLS_RAW" "CONFIG_BAD" "CONFIG_LOCAL" "DISABLED_LOG" "FILTER_SQL"
    "FIXTURE" "HYDROGEN_A_PID" "HYDROGEN_BAD_PID" "HYDROGEN_B_PID" "HYDROGEN_DISABLED_PID"
    "MSSQL_CONTAINER" "MSSQL_SQLCMD" "NATS62_BROKER_UP" "NATS62_HAVE_BIN" "NATS62_UP_MARK"
    "NATS_HELPERS_NAME" "NATS_HELPERS_VERSION" "NATS_LOG" "NATS_SERVER_BIN" "NATS_SERVER_PID"
    "PKS_JSON" "PKS_RAW" "PK_FILTER" "PORT_A" "PORT_B" "PORT_BAD" "PORT_CLOSED" "PORT_DISABLED"
    "PORT_MONITOR" "PORT_NATS" "PORT_WS_A" "PORT_WS_B" "PROM_A" "PROM_B" "REQUESTED" "RUNTIME_A"
    "RUNTIME_B" "RUNTIME_BAD" "SCHEMA_FROM_CLI" "SHUTDOWN_ACTIVITY" "SQLITE_A" "SQLITE_ARTIFACT"
    "SQLITE_B" "SQLITE_BAD" "SUBSZ_FILE" "VARZ_FILE" "WEBSOCAT_BIN" "WS_EMPTY_OUT" "WS_EMPTY_PID"
    "WS_SUB_OUT" "WS_SUB_PID" "NAT62_API_DETAIL" "NATS62_LOGIN_HTTP" "NATS62_TOKEN"
    # First found in tests/test_63_conduit_webhook.sh    
    "HYDROGEN_TEST_WEBHOOK_SECRET"
    # First found in tests/test_64_queryref_transactions.sh     
    "TXN_CASES_FAILED" "TXN_CONFIG_FILE" "TXN_DESCRIPTION" "TXN_FAIL_157" "TXN_FAIL_158"
    "TXN_LOG_SUFFIX"    
    # First found in tests/test_91_cppcheck.sh
    "CACHE_HITS_FMT" "FILES_TO_RUN_FMT" "OTHER_ISSUES_FMT"
    # First found in tests/test_93_jsonlint.sh
    "CONFIG_COUNT" "JSONSCHEMA_CLI" "SCHEMA_FILE"
    # First found in tests/lib/discrepancy.sh
    "BLACKBOX_ONLY" "DISCREPANCY_NAME" "DISCREPANCY_VERSION" "SUMMARY_ONLY" "UNITY_ONLY"
    # First found in extras/hydrogen_flush.sh
    "CONFIGS_DIR" "VAR"                      
    # First found in extras/make_email.sh
    "MUTT_TIMEOUT"
    # First found in extras/make_trials.sh
    "BASELINE_FILE" "DEADCODE_BUILD_OUTPUT" "DEADCODE_LINK_ERRORS" "DEADCODE_LIST_FILE"
    "DEADCODE_OBJ_DIR" "DEAD_COUNT" "DEAD_FUNCS" "ELAPSED_FMT" "FUNC_COUNT" "GLOBAL_SYMS"
    "REMOVED_SECTIONS" "REPORTABLE_DEAD"
    # First found in extras/setup_victoria_logs_dev.sh
    "K8S_NAMESPACE" "K8S_NODE_NAME" "K8S_POD_NAME" "VICTORIALOGS_LVL" "VICTORIALOGS_URL"
    "K8S_CONTAINER_NAME"
    # First found in extras/terminal-launcher.sh
    "API_KEY" "BROWSER_CMD" "LAUNCHER_FILE" "PASSWORD" "PASSWORD_FILE" "SCRIPT_NAME" "SERVER_URL"
    "TERMINAL_PROTOCOL" "TERMINAL_URL" "TZ" "USERNAME" "LOCAL_SERVER_PID" "LOCAL_SERVER_PORT"
    # First found in extras/test-ws-connection.sh and friends     
    "MAINTENANCE_DURATION" "WS_KEY" "WS_URL" "DELAY_INTERVALS" "EXIT" "FAILED" "FIFO"
    "FULL_URL" "INTERVAL" "MAINTENANCE_PINGS" "MAINTENANCE_PING_INTERVAL" "PASSED" "PROTO"
    "RECV" "TOTAL" "RUN_DELAYED_TESTS" "RUN_IMMEDIATE_TEST" "RUN_MAINTENANCE_TEST" "SENT"
    "SEQUENTIAL_COUNT" "TEST_RESET" "VERBOSE" "WS_EXIT" "WS_PID" "WS_PROTOCOL" "TEST_REQUEST"
    # first found in tests/lib/argent_mcp_helpers.sh
    "ARGENT_CASE_N" "ARGENT_HDR" "ARGENT_JWT" "ARGENT_MCP_HELPERS_NAME" "ARGENT_MCP_HELPERS_VERSION"
    "ARGENT_RESULT" "ARGENT_RPC_ID" "ARGENT_SESSION" "ARGENT_URL"     
    # First found in tests/lib/oidc_rp_helpers_link.sh
    "MOCK_KC_LOG" "MOCK_KC_PID"
    "MOCK_KC_PORT" "MOCK_KC_SCRIPT" "MOCK_SUBJECT" "OIDC_CHAIN_ERROR" "OIDC_CHAIN_HANDOFF" "OIDC_CHAIN_STATUS"
    # First found in tests/lib/conduit_server.sh
    "CONDUIT_STARTUP_TIMEOUT" "CONDUIT_WEBSERVER_READY_TIMEOUT" "CONDUIT_MIGRATION_TIMEOUT"
    # Remaining tests    
    "BLACKBOX_COVERAGE_DIR" "CACHED_VALIDATIONS" "CAPTURE_LOG" "CLOC_EXIT_CODE" "CLOC_PID" "CODE_LINES" 
    "CONFIG_1" "CONFIG_2" "CONFIG_PATH" "CONTENT_TEST_RESULT" "CPPCHECK_OUTPUT" "CROSS_CONFIG_404_TEST_RESULT" 
    "CSS_COUNT" "CURL_FORMAT" "C_COUNT" "C_COUNT_FMT" "DQM_INIT_TIMEOUT" "ENGINE_NAME" "ENGINE_REF" "EXPECTED_ERRORS" 
    "EXPECTED_WARNING" "FAILED_GENERATIONS" "FAILED_VALIDATIONS" "FILES_COUNT" "FILES_TO_RUN" "FILES_WITH_ISSUES" 
    "FILTERED_LOG" "FILTER_LOG" "HAS_EXPECTED" "HAS_OVERSIZED" "HEALTH_TEST_RESULT" "HTML_COUNT" "INDEX_TEST_RESULT" 
    "INFO_TEST_RESULT" "INTENTIONAL_ERROR_FILE" "ISSUE_COUNT" "JAVASCRIPT_TEST_RESULT" "JSON_COUNT" "JSON_ISSUES" 
    "JS_COUNT" "LARGEST_FILE" "LARGEST_LINES" "LARGE_FILES_LIST" "LARGE_FILE_COUNT" "LARGE_FILE_THRESHOLD" 
    "LINE_COUNT_FILE" "LINT_OUTPUT_LIMIT" "LOCCOUNT" "LOG_LINE_PATTERN" "LUACHECK_OUTPUT" "LUA_COUNT" 
    "MAX_SOURCE_LINES" "MD_COUNT" "NC_PID" "OTHER_ISSUES" "PACKET_LOG" "PASSED_VALIDATIONS" "REDIRECT_TEST_RESULT" 
    "SERVER_PORT" "SERVER_READY" "SHELLCHECK_CACHE_DIR" "SHELLCHECK_DIRECTIVE_TOTAL" 
    "SHELLCHECK_DIRECTIVE_WITHOUT_JUSTIFICATION" "SHELLCHECK_DIRECTIVE_WITH_JUSTIFICATION" "SHELL_COUNT" 
    "SHELL_ISSUES" "SOURCE_FILES_LIST" "SPECIFIC_FILE_TEST_RESULT" "STATS" "SUCCESSFUL_GENERATIONS" 
    "SWAGGER_JSON_TEST_RESULT" "TCAP_PID" "TEMP_LOG" "TEMP_NEW_LOG" "TEMP_OUTPUT" "TEST_TEST_RESULT" 
    "TOPLIST" "TOTAL_COMBINATIONS" "TOTAL_DESIGNS" "TOTAL_FILES" "TOTAL_MIGRATIONS" "TRACED_LOG" 
    "TRAILING_SLASH_TEST_RESULT" "VALIDATION_DURATION" "VALIDATION_END_TIME" "VALIDATION_START_TIME" 
    "WEBSOCKET_KEY_VALIDATED" "XML_COUNT"  "TEMP_COMBINED_JSON"
    "ENGINE_SKIPPED" "ENGINE_UTILS_WARNED" "EXERCISE_CONFIG" "JIS" "JSON_INGEST_SCHEMA_START"
    "JSON_PAYLOAD_PATTERN" "RANGE_SPEC" "_FILTERED_CONFIG"    
    # Group 40 test work
    "GROUP40_CONNECT_RETRIES" "GROUP40_CONNECT_TIMEOUT" "GROUP40_HTTP_MAX_TIME" "GROUP40_HTTP_NAME"
    "GROUP40_HTTP_VERSION" "GROUP40_READY_TIMEOUT" "GROUP40_SHUTDOWN_TIMEOUT" "GROUP40_SLOW_SECS"
    "GROUP40_STARTUP_TIMEOUT"
    # First found in extras
    "ALL_SRCS" "BUILD_CMD" "BUILD_OUTPUT" "ELAPSED_TIME" "EMAIL_BODY" "ERRORS" "EXECUTABLE_PATH"
    "FORMATTED_FAILED" "FORMATTED_PASSED" "IGNORED_SRCS" "MAP_FILE" "METRICS_JSON" "MOCKS_C_INCLUDES"
    "QUICK_MODE" "REL_PATH" "REPORTABLE_SRCS" "SUBJECT" "TEST_EXIT_CODE" "TEST_RELATIVE_PATH"     
    "TEST_SOURCE_FILE" "TOTAL_FAILED" "TOTAL_PASSED" "TRIMMED_ELAPSED_TIME" "UNITY_BUILD_DIR"     
    "UNITY_BUILD_OUTPUT" "UNITY_C_INCLUDES" "UNITY_ERRORS" "UNITY_SRC_DIR" "UNUSED_SRCS" "USED_OBJS"
    "USED_SRCS" "VERSION_FULL" "TEMP_DIR" "HYDROGEN_DIR" "PROJECT_ROOT"
    "ERROR_COUNT" "FINAL_ERROR_COUNT" "UNITY_ERROR_COUNT" "NEW_STATIC" "STATIC_BASELINE"
    # First found in tests/artifacts
    "SQL_FILE" "TEMP_CREATE" "TEMP_TEST" 
    # First found in payloads/payload-generate.sh
    "BLUE" "BOLD" "COMPRESSED_TAR_FILE" "CYAN" "EXTRACTED_DIR" "FAIL" "GREEN" "INFO" "MAGENTA" "PASS"
    "PATH1" "PATH2" "PATH3" "RED" "SWAGGERUI_DIR" "SWAGGERUI_VERSION" "TAR_FILE" "WARN" "XTERMJS_DIR" "YELLOW" 
    # First found in payloads/swagger-generate.sh
    "API_DIR" "OUTPUT_FILE" "PATH4" "PATHS_FILE" "RED" "TAGS_FILE"     
    # First found in payloads/terminal-generate.sh
    "ARTIFACTS_DIR" "XTERMJS_DIR" "XTERMJS_VERSION_FILE" "XTERM_ATTACH_VERSION" "XTERM_FIT_VERSION" "XTERM_JS_VERSION" 
    # First found in extras/database_load.sh and extras/database_reset.sh
    "ASSUME_YES" "CONN_DATABASE" "IS_TTY" "TABLE_LINES" "TEST_YDB_PID"
    "CONN_ENGINE" "CONN_HOST" "CONN_PASS" "CONN_PORT" "CONN_SCHEMA" "CONN_USER" "DB2_COUNT"
    "DB2_OPEN" "DRY_RUN" "ENGINE_FILTER" "FAILS" "GROUP_FILTER" "HYDROGEN_BIN_OVERRIDE" "LOG_DIR"    
    # First found in extras/hm_browser.sh
    "DEFAULT_CONFIG" "DEFAULT_OUTPUT" "OUTPUT_DIR"                  
    # First found in extras/firefbird/start.sh and friends
    "DB_NAME" "DB_PATH" "FIREBIRD_HOST" "FIREBIRD_PORT" "FIREBIRD_SERVICE"
    "FIREBIRD_SYSDBA_PASSWORD" "MAX_WAIT" "SERVER" "SYSDBA" "WAITED"    
    "FIREBIRD_INCLUDE" "SO_BROTLI" "SO_JSON" "UDR_DIR"
    "EUID" "FIREBIRD_CREATE_DB_SCRIPT" "FIREBIRD_EXTRAS_DIR" "FIREBIRD_START_SCRIPT"
    "FIREBIRD_STOP_SCRIPT" "FIREBIRD_USER" "LOCKDIR" "SECPATH"
    "FIREBIRD" "SYSDBA_PASSWORD" "FIREBIRD_DB_PATH"
    "ARG1" "AUTH_PROBE" "CREATE_MODE" "DEFAULT_DEMO_PATH" "DEFAULT_TEST_PATH" "DEMO_PATH"
    "FB_FLUSH_PATH" "ONEOFF_PATH" "PKEXEC_UID" "PRIMARY_PATH" "TEST_PATH" "_ART"
    # First found in extras/mailval/gen_sert.sh
    "CERT" "HERE" "KEY" 
    # First found in extras/mssql_server/start.sh and friends
    "CONTAINER_NAME" "DROP_EXISTING" "IMAGE_NAME" "MSSQL_HOST" "MSSQL_PORT" "SA_PASSWORD" "TEST_DB"
    "TEST_SCHEMA" "TOTAL_MEM_GB"
    # First found in extras/schematool.sh
    "ADAPTER" "DATABASE" "DATA_JSON" "DATE_CMD" "DB_DIR" "DB_JSON" "DB_LABEL" "DEL_FILE" "DISPLAY_STAMP" "DRY_DISK"
    "DUMP_DB" "DUMP_DB_PATH" "DUMP_OUT" "EMIT_EXPECTED" "EMIT_EXPECTED_PATH" "EXPECTED_JSON" "EXPECT_OUT"
    "FORMAT" "FROM_REF" "HOST" "INCLUDE_DIAGRAM" "INCLUDE_OK" "INCLUDE_REVERSE" "LAYOUT_JSON" "MAX_REF"
    "MIGRATIONS" "MIG_OUT" "MIN_REF" "NORMALIZE" "NO_SQL" "ONLY_FAILURES" "OUT" "OUT_DIR" "PASSWORD_ENV"
    "PASS_SQL" "QUALIFIED" "RAW" "RC" "ROW_COUNT" "ROW_N" "SAFE" "SCHEMA" "SCHEMA_LABEL"
    "SCRIPT" "SCRIPTING_LLM_PROBE_MODEL" "SCRIPTING_MOCK_LLM_URL" "SCRIPT_PATH" "DB_USE" "LUA" "LUA_DIR" "SCHEMA_ARG"
    "SQL" "SQL_OUT" "TO_REF" "USER_NAME" "UTC_STAMP" "VERSION" "WHERE" "WORK" "WORK_DIR"                             
    "AUDIT_EXIT" "CONN_OK" "COUNTS_LINE" "DB_MAX_APPLY" "DISK_ALL_JSON" "DISK_JSON" "DISK_MAX"
    "FINDINGS_JSON" "FOOTER" "FULL_AUDIT" "MIG_PATH" "OTP_MAX_RECIPIENT"
    "SAVED_FROM" "SAVED_TO" "SUBTITLE" "OTP_STATUS_CONSUMED" "OTP_STATUS_MAX_ATTEMPTS"
    "ACURANZO_DB_SCHEMA" "MYSQL_DB_SCHEMA" "MARIADB_DB_SCHEMA" "CNT_DRIFT" "CNT_MAPPLY" "CNT_MLOAD" "CNT_OK" "CNT_ORPHAN"
    "EXIT_LABEL" "HYDROTST_DB_SCHEMA" "SCHEMATOOL_DB_SCHEMA" "TITLE_DB" "SCHEMATOOL"
    "CATALOG" "CATALOG_AUDIT" "CATALOG_EXIT" "CAT_CHK" "CAT_DATA_JSON" "CAT_EXIT_LABEL" "CAT_EXPECTED_JSON"
    "CAT_FINDINGS_JSON" "CAT_LIVE_JSON" "CAT_MC" "CAT_MT" "CAT_NULL" "CAT_OK" "CAT_OUT" "CAT_ROWS" "COLS_JSON"
    "CONN_SCRIPT" "DUMP_CATALOG" "DUMP_CATALOG_PATH" "ERR" "EXPORT_FILE" "FINAL_EXIT" "ONLY_TABLES"
    "PK_JSON" "PRAGMA_OUT" "PRC" "RENDER_MODE" "SCHEMA_SQL" "SCHEMA_U" "SCHEMA_USE" "SQL_EXPORT"
    "TABLES_CSV" "TABLES_JSON" "TABLE_FILTER" "TBL_N" "MIGRATIONS_DIR" "ROW_GROUP_SIZE" "SQLITE_DB"
    "DETAIL_MAX_LINES" "ENGINE_REQUESTED" "LITHIUM_5C_DB_USER" "SUMMARY" "YUGABYTE_DB_SCHEMA" "NDJSON"
    "CANVAS_DB_SCHEMA"     "ROWS_EXPECTED_JSON" "ROWS_FINDINGS_JSON" "ROWS_LIVE_JSON"
    # First found in extras/schemahelper.sh and friends
    "ALLOW_WRITE_ARG" "CLEANUP_PACKET" "FIXTURE_DIR" "LUACHECK_OK" "LUA_APP" "LUA_FULL"
    "LUA_PATH_SETUP" "LUA_SCRIPT" "LUA_VER" "MIGRATIONS_ABS" "MIGRATIONS_ARG" "OUT_DIR_ABS"
    "OUT_DIR_ARG" "PACKET_DIR" "PACKET_DIR_ABS" "PACKET_DIR_ARG" "QUEUE_TEST" "REAUDIT_TEST"
    "REF_ARG" "REUSE_ARG" "SCHEMAGUI" "SCHEMAGUI_SH" "SCHEMALUA" "SCHEMATOOL_SH"
    "SCHEMATOOL_VERSION" "SMOKE_RC" "STATE_DIR" "STATE_FILE" "STATE_FILE_ARG" "TP_TEST" "TRACK_ARG"
    "VER_OUT" "WRAPPER_ABS" "WRAPPER_ARG" "DECODE_TEST" "LUA_CPATH"
    "KEEP_WORK_DIR" "KEEP_WORK_DIR_ARG" "LUAP_OK" "LUAP_OUT" "LUAV_OUT" "SCH_HELP_OUT"
    "WORK_DIR_ABS" "WORK_DIR_ARG" "WORK_DIR_OPT"   
    "SCHEMAHELPER_HELPERS_NAME" "SCHEMAHELPER_HELPERS_VERSION" "SCHEMAHELPER_LUA_DIR"
    # first found in extras/function_coverage.sh and friends
    "ALL_FUNCS_FILE" "ALL_TESTS_DIR" "ANY_TESTS_FILE" "COVERAGE_DATA" "COVERAGE_GCDA"
    "COVERAGE_GCOV" "COVERAGE_GCOV_DIR" "FUNC_DATA_FILE" "RESULTS_FILE" "SCRAPE_LAST_ATTEMPTS"
    "SRC_PATH" "TEST_SEARCH_DIR" "TMPDIR_WORK" "UNITY_DATA" "UNITY_GCDA" "UNITY_GCOV"
    "UNITY_GCOV_DIR" "UNITY_TESTS_DIR" "SCRAPE_LAST_HTTP_CODE" "SCRAPE_STATUS_FILE"
    # tests/lib/blob_coverage.sh
    "BLOB_COVERAGE_NAME" "BLOB_COVERAGE_VERSION" "BLOB_COV_PNG_FINAL" "BLOB_COV_PNG_LEN"
    "BLOB_COV_PNG_URL" 
    # tests/lib/oidc_rp_helpers_backchannel.sh
    "OIDC_AP_CONFIG" "OIDC_AP_DB" "OIDC_AP_HITS" "OIDC_AP_KEY" "OIDC_AP_NAME"
    "OIDC_AP_PATH" "OIDC_AP_PORT" "OIDC_BC_CONFIG" "OIDC_BC_NAME" "OIDC_BC_PATH" "OIDC_BC_PORT"
    "OIDC_BC_VERSION"
)

# Environment variables array
# Format: name|tests|brief_desc|long_desc
declare -a ENV_VARS=(
    # "VAR_NAME | TESTS | BRIEF_DESC | LONG_DESC"
    # Needed for project build
    "PHILEMENT_ROOT|all|Hydrogen project root|Root directory path of the Hydrogen project. Required for all test scripts and build processes."
    "HYDROGEN_ROOT|all|Hydrogen project root|Root directory path of the Hydrogen project. Required for all test scripts and build processes."
    "HYDROGEN_DOCS_ROOT|all|Hydrogen project root|Root directory path of the Hydrogen project. Required for all test scripts and build processes."
    "HELIUM_ROOT|all|Helium project root|Root directory path of the Helium project. Required for payload generation and cross-project operations."
    "HELIUM_DOCS_ROOT|all|Helium project root|Root directory path of the Helium project. Required for payload generation and cross-project operations."
                              
    # Key project parameters
    "HYDROGEN_ENGINES|30-73|supported databases|Database engines that can be tested against - used when running build on platforms like GitHub where not all DBs are installed"
    "HYDROGEN_SCHEMA|10-69|schema validation|The location of the JSON schma file (2020-12) used for validating Hydrogen configuration files."
    "HYDROGEN_DEV_EMAIL|02,12|Developer email|The email address of the developer responsible for this Hydrogen instance. Used for notifications and support contact."

    # Demo config
    "HYDROGEN_DEMO_API_KEY|40-49|Application Key|Used to authenticate client apps to the Hydrogen API."    
    "HYDROGEN_DEMO_JWT_KEY|40-49|JWT Key|Used to sign JWT tokens for Hydrogen API authentication."
    "HYDROGEN_DEMO_USER_NAME|40-49|Username|Used to test login and authentication processes."    
    "HYDROGEN_DEMO_USER_PASS|40-49|Password|Used to test login and authentication processes." 
    "HYDROGEN_DEMO_ADMIN_NAME|40-49|Username|Used to test login and authentication processes."    
    "HYDROGEN_DEMO_ADMIN_PASS|40-49|Password|Used to test login and authentication processes." 
    "HYDROGEN_DEMO_EMAIL|40-49|Password|Used to test login and authentication processes." 
        
    # Security keys
    "HYDROGEN_INSTALLER_LOCK|02|Payload encryption key|RSA private key used for encrypting payload data. Must be base64 encoded and valid RSA format."
    "HYDROGEN_INSTALLER_KEY|02|Payload encryption key|RSA private key used for encrypting payload data. Must be base64 encoded and valid RSA format."
    "PAYLOAD_LOCK|02,12|Payload encryption key|RSA private key used for encrypting payload data. Must be base64 encoded and valid RSA format."
    "PAYLOAD_KEY|02,12|Payload encryption key|RSA private key used for encrypting payload data. Must be base64 encoded and valid RSA format."
    "WEBSOCKET_KEY|02,12|WebSocket authentication key|Key used for WebSocket connections and authentication."
    "WEBSOCKET_TERMINAL_KEY|02,26|WebSocket terminal authentication key|Key used for WebSocket Terminal connections and authentication."
                   
    # MySQL demo
    "MYSQL_DB_HOST|30-35|MySQL database host|Hostname or IP address of the MySQL database server."
    "MYSQL_DB_NAME|30-35|MySQL database name|Name of the MySQL database."
    "MYSQL_DB_USER|30-35|MySQL database user|Username for connecting to the MySQL database."
    "MYSQL_DB_PASS|30-35|MySQL database password|Password for connecting to the MySQL database."
    "MYSQL_DB_PORT|30-35|MySQL database port|Port number for the MySQL database server."
    "MYSQL_DB_TYPE|30-35|MySQL database type|Type of the MySQL database (e.g., mysql)."

    # MariaDB demo
    "MARIADB_DB_HOST|30-35|MariaDB database host|Hostname or IP address of the MariaDB database server."
    "MARIADB_DB_NAME|30-35|MariaDB database name|Name of the MariaDB database."
    "MARIADB_DB_USER|30-35|MariaDB database user|Username for connecting to the MariaDB database."
    "MARIADB_DB_PASS|30-35|MariaDB database password|Password for connecting to the MariaDB database."
    "MARIADB_DB_PORT|30-35|MariaDB database port|Port number for the MariaDB database server."
    "MARIADB_DB_TYPE|30-35|MariaDB database type|Type of the MariaDB database (e.g., mariadb)."

    # PostgreSQL demo
    "ACURANZO_DB_HOST|30-35|Acuranzo database host|Hostname or IP address of the Acuranzo database server."
    "ACURANZO_DB_NAME|30-35|Acuranzo database name|Name of the Acuranzo database."
    "ACURANZO_DB_USER|30-35|Acuranzo database user|Username for connecting to the Acuranzo database."
    "ACURANZO_DB_PASS|30-35|Acuranzo database password|Password for connecting to the Acuranzo database."
    "ACURANZO_DB_PORT|30-35|Acuranzo database port|Port number for the Acuranzo database server."
    "ACURANZO_DB_TYPE|30-35|Acuranzo database type|Type of the Acuranzo database (e.g., postgres)."

    # YugabyteDB demo
    "YUGABYTE_DB_HOST|30-35|Acuranzo database host|Hostname or IP address of the Acuranzo database server."
    "YUGABYTE_DB_NAME|30-35|Acuranzo database name|Name of the Acuranzo database."
    "YUGABYTE_DB_USER|30-35|Acuranzo database user|Username for connecting to the Acuranzo database."
    "YUGABYTE_DB_PASS|30-35|Acuranzo database password|Password for connecting to the Acuranzo database."
    "YUGABYTE_DB_PORT|30-35|Acuranzo database port|Port number for the Acuranzo database server."
    "YUGABYTE_DB_TYPE|30-35|Acuranzo database type|Type of the Acuranzo database (e.g., postgres)."

    # DB2 demo
    "HYDROTST_DB_NAME|30-35|Acuranzo database name|Name of the Acuranzo database."
    "HYDROTST_DB_USER|30-35|Acuranzo database user|Username for connecting to the Acuranzo database."
    "HYDROTST_DB_PASS|30-35|Acuranzo database password|Password for connecting to the Acuranzo database."
    "HYDROTST_DB_TYPE|30-35|Acuranzo database type|Type of the Acuranzo database (e.g., postgres)."

    # Firebird demo
    "FIREBIRD_SYSDBA_PASSWORD|37,40|Firebird sysadmin password|Password for the Firebird SYSDBA user. Used by create_test_db.sh for initial database creation. Maps to Hydrogen Pass."
    "FIREBIRD_DB_PATH_TEST|37|Firebird test DB path|Filesystem path to hydrogen_test.fdb (Test 37). Maps to Hydrogen Database."
    "FIREBIRD_DB_PATH_DEMO|40,43,45,46,47,58|Firebird demo DB path|Filesystem path to hydrogen_demo.fdb (Test 40+). Maps to Hydrogen Database."
    "FIREBIRD_DB_USER|37,40|Firebird database user|Username for the Firebird database account used by tests (non-SYSDBA). Falls back to SYSDBA."
    "FIREBIRD_DB_PASS|37,40|Firebird database password|Password for the Firebird database account used by tests. Falls back to FIREBIRD_SYSDBA_PASSWORD."

    # MS SQL Server demo
    "MSSQL_DB_NAME|39,40|MS SQL Server database name|Name of the MS SQL Server database."
    "MSSQL_DB_USER|39,40|MS SQL Server database user|Username for connecting to the MS SQL Server database."
    "MSSQL_SA_PASSWORD|39,40|MS SQL Server database password|Password for connecting to the MS SQL Server database."
    "MSSQL_DB_PORT|39,40|MS SQL Server database port|Port number for the MS SQL Server database server."
    "MSSQL_DB_TYPE|39,40|MS SQL Server database type|Type of the MS SQL Server database (e.g., mssql)."
    "MSSQL_DB_HOST|39,40|MS SQL Server database host|Hostname or IP address of the MS SQL Server database server."

    # Cap server aka ChaCha 
    "CHACHA_SECRET|56|ChaCha (Cap) Server secret|Secret key."
    "CHACHA_SITEID|56|ChaCha (Cap) Server SiteID|Unique identifier for this usage."
    "CHACHA_SERVER|56|ChaCha (Cap) Server|URL for server."
    
)

# Function to check if environment variable is set and not empty
check_env_var() {
    local var_name="$1"
    local var_value="${!var_name:-}"
    [[ -n "${var_value}" ]]
}

# Function to get env var info from array
get_env_info() {
    local var_name="$1"
    local info_type="$2"  # tests, brief, long
    for entry in "${ENV_VARS[@]}"; do
        IFS='|' read -r name tests brief long <<< "${entry}"
        if [[ "${name}" == "${var_name}" ]]; then
            case "${info_type}" in
                "tests") echo "${tests}" ;;
                "brief") echo "${brief}" ;;
                "long") echo "${long}" ;;
                *) return 1 ;;
            esac
            return 0
        fi
    done
    return 1
}

# Check defined environment variables
for entry in "${ENV_VARS[@]}"; do
    IFS='|' read -r var_name tests brief_desc long_desc <<< "${entry}"
    
    print_subtest "${TEST_NUMBER}" "${TEST_COUNTER}" "${brief_desc} (${var_name})"
    
    # shellcheck disable=SC2310 # We want to continue even if the test fails
    if check_env_var "${var_name}"; then
        print_result "${TEST_NUMBER}" "${TEST_COUNTER}" 0 "${var_name} is set"
    else
        print_message "${TEST_NUMBER}" "${TEST_COUNTER}" "${long_desc}"
        print_result "${TEST_NUMBER}" "${TEST_COUNTER}" 1 "${var_name} is not set or is empty"
        EXIT_CODE=1
    fi
done

# Function to check if variable is in whitelist
is_whitelisted() {
    local var_name="$1"
    for wl_var in "${ENV_WHITELIST[@]}"; do
        if [[ "${wl_var}" == "${var_name}" ]]; then
            return 0
        fi
    done
    return 1
}


# Search for additional environment variables in project configs and scripts
print_message "${TEST_NUMBER}" "${TEST_COUNTER}" "Search for additional environment variables in project"

# Get all env vars from project files using the shared get_vars functions
CONFIG_VARS=$(extract_env_vars_from_files "${PROJECT_DIR}/tests/configs" "json_only")    # JSON only for configs
SCRIPT_VARS=$(extract_env_vars_from_files "${PROJECT_DIR}/tests" "shell_only")           # Shell only for tests
EXTRAS_VARS=$(extract_env_vars_from_files "${PROJECT_DIR}/extras" "shell_only")         # Shell only for extras
PAYLOAD_VARS=$(extract_env_vars_from_files "${PROJECT_DIR}/payloads" "shell_only")      # Shell only for payloads

# Combine and deduplicate
ALL_FOUND_VARS=$(echo -e "${CONFIG_VARS}\n${SCRIPT_VARS}\n${EXTRAS_VARS}\n${PAYLOAD_VARS}" | grep -v '^$' | sort | uniq)

# Collect undocumented names for a copy/paste ENV_WHITELIST block after the table
UNDOCUMENTED_VARS=""

# grep -n of a printf '\n ...' source line includes a literal \n. print_message
# then uses echo -e / %b, which expands that \n and dumps the rest of the snippet
# as extra log lines. Keep only file:line and collapse remaining backslashes.
sanitize_found_at() {
    local raw="${1}"
    local loc=""
    local snippet=""
    loc="${raw%%:*}"
    raw="${raw#*:}"
    loc="${loc}:${raw%%:*}"
    snippet="${raw#*:}"
    snippet="${snippet#"${snippet%%[![:space:]]*}"}"
    snippet="${snippet//\\n/ }"
    snippet="${snippet//\\/}"
    if [[ ${#snippet} -gt 80 ]]; then
        snippet="${snippet:0:77}..."
    fi
    printf '%s' "${loc}: ${snippet}"
}

# Check each found var
for var_name in ${ALL_FOUND_VARS}; do
    # Skip if already in our defined list
    # shellcheck disable=SC2310 # We want to continue even if the test fails
    if get_env_info "${var_name}" "tests" >/dev/null 2>&1; then
        continue
    fi

    # Skip if whitelisted
    # shellcheck disable=SC2310 # We want to continue even if the test fails
    if is_whitelisted "${var_name}"; then
        continue
    fi

    print_subtest "${TEST_NUMBER}" "${TEST_COUNTER}" "Additional env var: ${var_name}"

    # Find which file contains this var (could be config or script)
    found_line=$(grep -rn "\${env\.${var_name}}" "${PROJECT_DIR}/tests/configs" 2>/dev/null | head -1 || true)
    if [[ -z "${found_line}" ]]; then
        found_line=$(grep -rn "\${${var_name}}" "${PROJECT_DIR}/tests" "${PROJECT_DIR}/extras" "${PROJECT_DIR}/payloads" --include="*.sh" 2>/dev/null | head -1 || true)
    fi
    if [[ -n "${found_line}" ]]; then
        sanitized_line=$(sanitize_found_at "${found_line}")
        print_message "${TEST_NUMBER}" "${TEST_COUNTER}" "Found at ${sanitized_line}"
    else
        print_message "${TEST_NUMBER}" "${TEST_COUNTER}" "Environment variable ${var_name} is referenced in project files."
    fi
    print_result "${TEST_NUMBER}" "${TEST_COUNTER}" 1 "${var_name} is not documented in ENV_VARS array"
    EXIT_CODE=1
    UNDOCUMENTED_VARS="${UNDOCUMENTED_VARS}${var_name}"$'\n'
done

print_message "${TEST_NUMBER}" "${TEST_COUNTER}" "Search complete"

# Count whitelist variables
WHITELIST_COUNT=${#ENV_WHITELIST[@]}

# Update test name to include whitelist count
if [[ "${WHITELIST_COUNT}" -gt 0 ]]; then
    TEST_NAME="Shell Variables  {BLUE}whitelist: $("${PRINTF}" "%'d" "${WHITELIST_COUNT}" || true) vars{RESET}"
fi

# Print completion table
print_test_completion "${TEST_NAME}" "${TEST_ABBR}" "${TEST_NUMBER}" "${TEST_VERSION}"

# Copy/paste block for ENV_WHITELIST in this script. Printed after the table
# so collected log output cannot interleave it, and so it is easy to grab.
if [[ -n "${UNDOCUMENTED_VARS}" ]]; then
    echo ""
    echo "Undocumented vars - paste into ENV_WHITELIST in tests/test_03_shell.sh:"
    format_vars_for_whitelist "${UNDOCUMENTED_VARS}"
    echo ""
fi

# Return status code if sourced, exit if run standalone                
${ORCHESTRATION:-false} && return "${EXIT_CODE}" || exit "${EXIT_CODE}"

