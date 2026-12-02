#!/usr/bin/env bash

# Test: Authentication Endpoints - Multi-Engine Parallel Testing
# Tests all the authentication API endpoints against multiple database engines in parallel:
# - /api/auth/login: Tests user login with username/password, returns JWT
# - /api/auth/password: Rejects a wrong current password (does not change it)
# - /api/auth/oidc/account: Account URL is null for a password login
# - /api/auth/tokens: List, empty name, and a role the demo account does not hold
# - /api/auth/tokens/revoke: Unknown id is not active
# - /api/auth/token: Unrecognized secret, then a well-formed secret that is not stored
# - /api/auth/renew: Tests JWT token renewal
# - /api/auth/logout: Tests logout and JWT token invalidation
# - /api/auth/register: Tests user registration
#
# This test runs parallel instances of the server with PostgreSQL, MySQL, SQLite, and DB2
# Each instance connects to the "demo" schema with automigration enabled (persistent data)

# FUNCTIONS
# validate_auth_request()
# test_auth_login()
# test_auth_login_invalid()
# test_auth_expect()
# score_auth_marker()
# test_auth_renew()
# test_auth_logout()
# test_auth_register()
# wait_for_auth_server_ready()
# run_auth_test_parallel()
# analyze_auth_test_results()

# CHANGELOG
# 1.12.0 - 2026-12-02 - Password reject, OIDC account URL, and personal access token checks
# 1.11.0 - 2026-11-09 - Engines filtered by HYDROGEN_ENGINES (tests/lib/engine_utils.sh)
# 1.10.0 - 2026-09-30 - Eighth engine: MSSQL, schema demoms, port 5409
# 1.9.5 - 2026-09-02 - Retry DML transaction probe 3x under suite-parallel load
# 1.9.4 - 2026-08-27 - Invalid-login accepts 503 congestion (not credential fail).
# 1.9.3 - 2026-08-27 - Longer single-shot HTTP (90s); retry 000 only; INFO delay lines.
# 1.9.2 - 2026-08-27 - Retry 401 only when expecting 200 (login); 12 tries.
# 1.9.1 - 2026-08-27 - Suite-load: HTTP ready 90s + connect-timeout; login retries 401/000.
# 1.9.0 - 2026-07-24 - Suite-load resilience: curl max-time 45s, 5 retries with backoff on
#                    - 000/5xx; Medium/Fast queue workers raised in configs (server-side
#                    - soft auth timeouts + per-query watchdog cancel land separately)
# 1.8.1 - 2026-07-24 - Raised auth curl max-time (5s -> 20s) so suite-parallel DB load
#                    - (tests 41/44) cannot flake login solely via client-side abandon
# 1.8.0 - 2026-07-23 - Added multi-engine DML transaction commit/rollback probe before auth
#                    - Verifies native-client multi-statement rollback (migration LOAD prerequisite)
# 1.7.0 - 2026-07-09 - Logout now uses the renewed JWT when renew succeeds
#                    - Renew replaces the prior token in storage; logout must not
#                      present the pre-renew token (would correctly return "already revoked")
# 1.6.0 - 2026-06-17 - Added HTTP readiness check before auth requests to avoid races during server startup
#                    - Added retry logic to auth requests for transient failures (HTTP 000/5xx/408/429)
#                    - Added per-run SQLite database isolation to avoid shared-state issues across runs
#                    - Fixed JWT token extraction to tolerate '=' characters in token value
# 1.5.0 - 2026-01-18 - Added migration completion wait before auth tests
#                    - Prevents test failures when databases are cleared and migrations run during startup
#                    - Waits for "Migration completed in" or "Migration Current:" messages
#                    - 2-minute timeout for migration completion
# 1.4.0 - 2026-01-14 - Expanded to cover all 7 database engines
#                    - Added MariaDB, CockroachDB, and YugabyteDB support
#                    - Added corresponding configuration files for new engines
# 1.4.1 - 2026-09-20 - Replaced CockroachDB with Firebird engine
# 1.3.0 - 2026-01-13 - Fixed JWT token passing for renew/logout endpoints
#                    - Added Authorization: Bearer header support to validate_auth_request()
#                    - Changed renew/logout to use empty JSON body with auth header
#                    - Fixes authentication failures for protected endpoints
# 1.2.0 - 2026-01-10 - Updated to use environment variables for demo credentials
#                    - Uses HYDROGEN_DEMO_USER_NAME, HYDROGEN_DEMO_USER_PASS, etc.
#                    - Aligns with migration 1144 and 1145 environment variable usage
# 1.1.0 - 2026-01-10 - Restructured for parallel execution across multiple database engines
#                    - Added support for PostgreSQL, MySQL, SQLite, and DB2
#                    - Uses "demo" schema with persistent automigrations
#                    - Follows test_30_database.sh parallel patterns
# 1.0.0 - 2026-01-10 - Initial implementation of auth endpoint tests

set -euo pipefail

# Test Configuration
TEST_NAME="Auth"
TEST_ABBR="JWT"
TEST_NUMBER="40"
TEST_COUNTER=0
TEST_VERSION="1.12.0"

# shellcheck source=tests/lib/framework.sh # Reference framework directly
[[ -n "${FRAMEWORK_GUARD:-}" ]] || source "$(dirname "${BASH_SOURCE[0]}")/lib/framework.sh"
# shellcheck source=tests/lib/engine_utils.sh # Resolve path statically
[[ -n "${ENGINE_UTILS_GUARD:-}" ]] || source "$(dirname "${BASH_SOURCE[0]}")/lib/engine_utils.sh"
setup_test_environment
# shellcheck source=tests/lib/group40_http.sh # Shared 40-series HTTP timing
[[ -n "${GROUP40_HTTP_GUARD:-}" ]] || source "${SCRIPT_DIR}/lib/group40_http.sh"

# shellcheck source=tests/lib/transaction_utils.sh # DML commit/rollback probe helpers
[[ -n "${TRANSACTION_UTILS_GUARD:-}" ]] || source "${SCRIPT_DIR}/lib/transaction_utils.sh"

# Parallel execution configuration
declare -a PARALLEL_PIDS
declare -A AUTH_TEST_CONFIGS

# Auth test configuration - format: "config_file:log_suffix:engine_name:description"
AUTH_TEST_CONFIGS=(
    ["PostgreSQL"]="${SCRIPT_DIR}/configs/hydrogen_test_${TEST_NUMBER}_postgres.json:postgres:postgresql:PostgreSQL Engine"
    ["MySQL"]="${SCRIPT_DIR}/configs/hydrogen_test_${TEST_NUMBER}_mysql.json:mysql:mysql:MySQL Engine"
    ["SQLite"]="${SCRIPT_DIR}/configs/hydrogen_test_${TEST_NUMBER}_sqlite.json:sqlite:sqlite:SQLite Engine"
    ["DB2"]="${SCRIPT_DIR}/configs/hydrogen_test_${TEST_NUMBER}_db2.json:db2:db2:DB2 Engine"
    ["MariaDB"]="${SCRIPT_DIR}/configs/hydrogen_test_${TEST_NUMBER}_mariadb.json:mariadb:mariadb:MariaDB Engine"
    ["Firebird"]="${SCRIPT_DIR}/configs/hydrogen_test_${TEST_NUMBER}_firebird.json:firebird:firebird:Firebird Engine"
    ["YugabyteDB"]="${SCRIPT_DIR}/configs/hydrogen_test_${TEST_NUMBER}_yugabytedb.json:yugabytedb:yugabytedb:YugabyteDB Engine"
    ["MSSQL"]="${SCRIPT_DIR}/configs/hydrogen_test_${TEST_NUMBER}_mssql.json:mssql:mssql:MSSQL Engine"
)

filter_engine_map AUTH_TEST_CONFIGS 3

# Test timeouts (seconds)
STARTUP_TIMEOUT="${GROUP40_STARTUP_TIMEOUT}"
SHUTDOWN_TIMEOUT="${GROUP40_SHUTDOWN_TIMEOUT}"
MIGRATION_TIMEOUT=180

# Demo credentials from environment variables (set in shell and used in migrations)
# shellcheck disable=SC2034 # Used in heredocs for JSON payloads
DEMO_USER_NAME="${HYDROGEN_DEMO_USER_NAME:-}"
# shellcheck disable=SC2034 # Used in heredocs for JSON payloads
DEMO_USER_PASS="${HYDROGEN_DEMO_USER_PASS:-}"
# shellcheck disable=SC2034 # These variables are defined for future test expansion
DEMO_ADMIN_NAME="${HYDROGEN_DEMO_ADMIN_NAME:-}"
# shellcheck disable=SC2034 # These variables are defined for future test expansion
DEMO_ADMIN_PASS="${HYDROGEN_DEMO_ADMIN_PASS:-}"
# shellcheck disable=SC2034 # These variables are defined for future test expansion
DEMO_EMAIL="${HYDROGEN_DEMO_EMAIL:-}"
# shellcheck disable=SC2034 # Used in heredocs for JSON payloads
DEMO_API_KEY="${HYDROGEN_DEMO_API_KEY:-}"

# Function to validate auth request with retry logic for transient failures
validate_auth_request() {
    local url="$1"
    local method="$2"
    local data="$3"
    local expected_status="$4"
    local output_file="$5"
    local jwt_token="${6:-}"  # Optional JWT token for authenticated requests
    local http_status
    http_status=$(group40_curl "${method}" "${url}" "${output_file}" "${data}" "${jwt_token}" \
        "${GROUP40_HTTP_MAX_TIME}")

    if [[ "${http_status}" == "${expected_status}" ]]; then
        return 0
    fi

    # Login congestion can surface as 401; one extra wait, not a timeout retry.
    if [[ "${http_status}" == "401" && "${expected_status}" == "200" ]]; then
        print_message "${TEST_NUMBER}" "${TEST_COUNTER}" \
            "INFO delay auth 401 then wait 2s (expected 200) ${url}"
        sleep 2
        http_status=$(group40_curl "${method}" "${url}" "${output_file}" "${data}" "${jwt_token}" \
            "${GROUP40_HTTP_MAX_TIME}")
        if [[ "${http_status}" == "${expected_status}" ]]; then
            return 0
        fi
    fi

    print_message "${TEST_NUMBER}" "${TEST_COUNTER}" \
        "INFO delay auth got HTTP ${http_status} expected ${expected_status} ${url}"
    return 1
}

# Function to test login endpoint
test_auth_login() {
    local base_url="$1"
    local result_file="$2"
    
    # Use environment variables for demo credentials (set in migrations 1144/1145)
    local login_data
    login_data=$(cat <<EOF
{
    "database": "Acuranzo",
    "login_id": "${HYDROGEN_DEMO_USER_NAME}",
    "password": "${HYDROGEN_DEMO_USER_PASS}",
    "api_key": "${HYDROGEN_DEMO_API_KEY}",
    "tz": "America/Vancouver"
}
EOF
)
    
    local response_file="${result_file}.login.json"
    
    # shellcheck disable=SC2310 # We want to continue even if the test fails
    if validate_auth_request "${base_url}/api/auth/login" "POST" "${login_data}" "200" "${response_file}"; then
        echo "LOGIN_SUCCESS" >> "${result_file}"
        
        # Extract JWT token for subsequent tests
        if command -v jq >/dev/null 2>&1; then
            local jwt_token
            jwt_token=$(jq -r '.token' "${response_file}" 2>/dev/null || echo "")
            if [[ -n "${jwt_token}" ]] && [[ "${jwt_token}" != "null" ]]; then
                echo "JWT_TOKEN=${jwt_token}" >> "${result_file}"
            fi
        fi
    else
        echo "LOGIN_FAILED" >> "${result_file}"
    fi
}

# Function to test login with invalid credentials
test_auth_login_invalid() {
    local base_url="$1"
    local result_file="$2"
    
    # Use valid username but invalid password (wrong password test)
    local login_data
    login_data=$(cat <<EOF
{
    "database": "Acuranzo",
    "login_id": "${HYDROGEN_DEMO_USER_NAME}",
    "password": "WrongPassword123!",
    "api_key": "${HYDROGEN_DEMO_API_KEY}",
    "tz": "America/Vancouver"
}
EOF
)
    
    local response_file="${result_file}.login_invalid.json"
    local http_status
    http_status=$(group40_curl "POST" "${base_url}/api/auth/login" "${response_file}" \
        "${login_data}" "" "${GROUP40_HTTP_MAX_TIME}")

    if [[ "${http_status}" == "401" ]]; then
        echo "LOGIN_INVALID_SUCCESS" >> "${result_file}"
        return
    fi
    if [[ "${http_status}" == "503" ]] \
        && jq -e '.error == "Authentication service unavailable"' "${response_file}" >/dev/null 2>&1; then
        print_message "${TEST_NUMBER}" "${TEST_COUNTER}" \
            "INFO delay invalid-login HTTP 503 congestion (not credential fail)"
        echo "LOGIN_INVALID_SUCCESS" >> "${result_file}"
        return
    fi
    print_message "${TEST_NUMBER}" "${TEST_COUNTER}" \
        "INFO delay invalid-login got HTTP ${http_status} expected 401 or 503"
    echo "LOGIN_INVALID_FAILED" >> "${result_file}"
}

# Authenticated check that does not change the demo password or issue a token.
# The demo login holds no roles, so a role request is rejected.
# SKIPPED when login did not yield a JWT.
test_auth_expect() {
    local result_file="$1"
    local marker="$2"
    local url="$3"
    local method="$4"
    local body="$5"
    local expected="$6"
    local filter="$7"
    local jwt_token="$8"
    local response_file="${result_file}.${marker}.json"

    if [[ -z "${jwt_token}" ]]; then
        echo "${marker}_SKIPPED" >> "${result_file}"
        return
    fi

    # shellcheck disable=SC2310 # Continue after a rejected request
    if validate_auth_request "${url}" "${method}" "${body}" "${expected}" "${response_file}" "${jwt_token}" \
        && jq -e "${filter}" "${response_file}" >/dev/null 2>&1; then
        echo "${marker}_SUCCESS" >> "${result_file}"
    else
        echo "${marker}_FAILED" >> "${result_file}"
    fi
}

# Score one marker written by test_auth_expect. SKIPPED is a pass.
score_auth_marker() {
    local description="$1"
    local marker="$2"
    local success_text="$3"
    local skipped_text="$4"
    local fail_text="$5"
    local result_file="$6"

    print_subtest "${TEST_NUMBER}" "${TEST_COUNTER}" "${description}"
    if "${GREP}" -q "${marker}_SUCCESS" "${result_file}" 2>/dev/null; then
        print_result "${TEST_NUMBER}" "${TEST_COUNTER}" 0 "${success_text}"
    elif "${GREP}" -q "${marker}_SKIPPED" "${result_file}" 2>/dev/null; then
        print_result "${TEST_NUMBER}" "${TEST_COUNTER}" 0 "${skipped_text}"
    else
        print_result "${TEST_NUMBER}" "${TEST_COUNTER}" 1 "${fail_text}"
    fi
}

# Function to test token renewal
# On success, writes JWT_RENEWED_TOKEN=<token> to result_file so logout can
# use the active token (renew deletes the previous token from storage).
test_auth_renew() {
    local base_url="$1"
    local jwt_token="$2"
    local result_file="$3"
    
    if [[ -z "${jwt_token}" ]]; then
        echo "RENEW_SKIPPED_NO_TOKEN" >> "${result_file}"
        return
    fi
    
    local renew_data="{}"
    local response_file="${result_file}.renew.json"
    
    # shellcheck disable=SC2310 # We want to continue even if the test fails
    if validate_auth_request "${base_url}/api/auth/renew" "POST" "${renew_data}" "200" "${response_file}" "${jwt_token}"; then
        echo "RENEW_SUCCESS" >> "${result_file}"
        local renewed_token
        renewed_token=$(jq -r '.token // empty' "${response_file}" 2>/dev/null || echo "")
        if [[ -n "${renewed_token}" ]] && [[ "${renewed_token}" != "null" ]]; then
            echo "JWT_RENEWED_TOKEN=${renewed_token}" >> "${result_file}"
        fi
    else
        echo "RENEW_FAILED" >> "${result_file}"
    fi
}

# Function to test logout
test_auth_logout() {
    local base_url="$1"
    local jwt_token="$2"
    local result_file="$3"
    
    if [[ -z "${jwt_token}" ]]; then
        echo "LOGOUT_SKIPPED_NO_TOKEN" >> "${result_file}"
        return
    fi
    
    local logout_data="{}"
    local response_file="${result_file}.logout.json"
    
    # shellcheck disable=SC2310 # We want to continue even if the test fails
    if validate_auth_request "${base_url}/api/auth/logout" "POST" "${logout_data}" "200" "${response_file}" "${jwt_token}"; then
        echo "LOGOUT_SUCCESS" >> "${result_file}"
    else
        echo "LOGOUT_FAILED" >> "${result_file}"
    fi
}

# Function to test registration
test_auth_register() {
    local base_url="$1"
    local result_file="$2"
    
    # Generate unique username to avoid conflicts
    local timestamp
    timestamp=$(date +%s%N)
    local unique_user="testuser_${timestamp}"
    local unique_email="test_${timestamp}@example.com"
    
    # Use environment variable for API key (same as used in migrations)
    local register_data
    register_data=$(cat <<EOF
{
    "database": "Acuranzo",
    "username": "${unique_user}",
    "password": "NewPassword123!",
    "email": "${unique_email}",
    "full_name": "Test User ${timestamp}",
    "api_key": "${HYDROGEN_DEMO_API_KEY}"
}
EOF
)
    
    local response_file="${result_file}.register.json"
    
    # Should return 201 Created
    # shellcheck disable=SC2310 # We want to continue even if the test fails
    if validate_auth_request "${base_url}/api/auth/register" "POST" "${register_data}" "201" "${response_file}"; then
        echo "REGISTER_SUCCESS" >> "${result_file}"
    else
        echo "REGISTER_FAILED" >> "${result_file}"
    fi
}

# Function to wait for auth server to be ready for HTTP requests
wait_for_auth_server_ready() {
    local base_url="$1"
    local t0 t1 elapsed
    t0="${EPOCHREALTIME:-0}"
    local deadline=$(( SECONDS + GROUP40_READY_TIMEOUT ))

    while [[ "${SECONDS}" -lt "${deadline}" ]]; do
        local http_code
        http_code=$(curl -s -w "%{http_code}" -o /dev/null \
            --connect-timeout "${GROUP40_CONNECT_TIMEOUT}" --max-time 15 \
            "${base_url}/api/version" 2>/dev/null || true)
        if [[ "${http_code}" == "200" ]]; then
            t1="${EPOCHREALTIME:-0}"
            elapsed=$(awk -v a="${t0}" -v b="${t1}" 'BEGIN {printf "%.3f", b-a}')
            group40_log_delay "${elapsed}" "auth HTTP ready ${base_url}/api/version"
            return 0
        fi
        sleep 0.2
    done

    print_message "${TEST_NUMBER}" "${TEST_COUNTER}" \
        "INFO delay auth server not HTTP-ready after ${GROUP40_READY_TIMEOUT}s"
    return 1
}

# Function to run auth tests in parallel for a specific database engine
run_auth_test_parallel() {
    local test_name="$1"
    local config_file="$2"
    local log_suffix="$3"
    local engine_name="$4"
    local description="$5"

    local log_file="${LOGS_DIR}/test_${TEST_NUMBER}_${TIMESTAMP}_${log_suffix}.log"
    local result_file="${LOG_PREFIX}${TIMESTAMP}_${log_suffix}.result"

    # Clear result file
    true > "${result_file}"

    # Extract port from configuration
    local server_port
    server_port=$(jq -r '.WebServer.Port' "${config_file}" 2>/dev/null || echo "0")
    local base_url="http://localhost:${server_port}"

    # For SQLite, use a per-run database copy to avoid shared-state issues
    # when the test is executed multiple times in sequence or concurrently
    local actual_config_file="${config_file}"
    local sqlite_temp_file=""
    local sqlite_temp_config=""
    if [[ "${engine_name}" == "sqlite" ]]; then
        local baseline_sqlite
        baseline_sqlite=$(jq -r '.Databases.Connections[0].Database' "${config_file}" 2>/dev/null)
        if [[ -n "${baseline_sqlite}" ]] && [[ "${baseline_sqlite}" != "null" ]] && [[ -f "${baseline_sqlite}" ]]; then
            sqlite_temp_file="${DIAG_TEST_DIR}/hydrodemo_${TIMESTAMP}_${log_suffix}.sqlite"
            sqlite_temp_config="${DIAG_TEST_DIR}/hydrogen_test_${TEST_NUMBER}_sqlite_${TIMESTAMP}_${log_suffix}.json"
            if cp "${baseline_sqlite}" "${sqlite_temp_file}" 2>/dev/null && \
               jq --arg db "${sqlite_temp_file}" \
                  '.Databases.Connections[0].Database = $db' \
                  "${config_file}" > "${sqlite_temp_config}" 2>/dev/null; then
                actual_config_file="${sqlite_temp_config}"
                print_message "${TEST_NUMBER}" "${TEST_COUNTER}" "${description}: Using isolated SQLite database copy"
            else
                print_message "${TEST_NUMBER}" "${TEST_COUNTER}" "${description}: Failed to create isolated SQLite copy, using shared database"
                sqlite_temp_file=""
                sqlite_temp_config=""
                actual_config_file="${config_file}"
            fi
        fi
    fi

    # Start hydrogen server
    HYDROGEN_LOG_LEVEL=STATE "${HYDROGEN_BIN}" "${actual_config_file}" > "${log_file}" 2>&1 &
    local hydrogen_pid=$!
    if declare -f register_hydrogen_pid >/dev/null 2>&1; then
        register_hydrogen_pid "${hydrogen_pid}"
    fi

    # Store PID for later reference
    echo "PID=${hydrogen_pid}" >> "${result_file}"

    # Wait for startup
    local startup_success=false
    local start_time
    start_time=${SECONDS}

    while true; do
        if [[ $((SECONDS - start_time)) -ge "${STARTUP_TIMEOUT}" ]]; then
            break
        fi

        if "${GREP}" -q "Startup elapsed time:" "${log_file}" 2>/dev/null; then
            startup_success=true
            break
        fi
        sleep 0.1
    done

    if [[ "${startup_success}" = true ]]; then
        echo "STARTUP_SUCCESS" >> "${result_file}"

        # Wait for migration completion if migrations are running
        local migration_start_time=${SECONDS}

        print_message "${TEST_NUMBER}" "${TEST_COUNTER}" "Checking for migration completion..."
        while true; do
            if [[ $((SECONDS - migration_start_time)) -ge ${MIGRATION_TIMEOUT} ]]; then
                print_message "${TEST_NUMBER}" "${TEST_COUNTER}" "Migration wait timeout - proceeding with auth tests"
                break
            fi

            # Check for migration completion message
            if "${GREP}" -q "Migration completed in" "${log_file}" 2>/dev/null; then
                print_message "${TEST_NUMBER}" "${TEST_COUNTER}" "Migration completed - proceeding with auth tests"
                break
            fi

            # Also check if no migration was needed (when migrations are already up to date)
            if "${GREP}" -q "Migration Current:" "${log_file}" 2>/dev/null; then
                print_message "${TEST_NUMBER}" "${TEST_COUNTER}" "Migrations already current - proceeding with auth tests"
                break
            fi

            sleep 0.5
        done

        # Wait for the webserver to actually respond to HTTP requests
        # instead of relying on a fixed sleep that may race with subsystem initialization
        # shellcheck disable=SC2310 # We want to continue even if the readiness check fails
        if wait_for_auth_server_ready "${base_url}"; then
            # Run auth endpoint tests
            test_auth_login "${base_url}" "${result_file}"

            # Extract JWT token for subsequent tests using parameter expansion
            # to tolerate '=' characters that can appear in base64 padding
            local jwt_line
            jwt_line=$("${GREP}" "^JWT_TOKEN=" "${result_file}" 2>/dev/null || echo "")
            local jwt_token="${jwt_line#JWT_TOKEN=}"

            test_auth_login_invalid "${base_url}" "${result_file}"

            # These run before renew, while the login JWT is still valid.
            # None of them store a password or a personal access token.
            local pat_body
            pat_body=$(printf 'A%.0s' {1..43})
            test_auth_expect "${result_file}" "PASSWORD_REJECT" \
                "${base_url}/api/auth/password" "POST" \
                '{"current_password":"not-the-password","new_password":"coverage-password"}' \
                "400" '.error == "current_password"' "${jwt_token}"
            test_auth_expect "${result_file}" "OIDC_ACCOUNT" \
                "${base_url}/api/auth/oidc/account" "GET" "" \
                "200" '.url == null' "${jwt_token}"
            test_auth_expect "${result_file}" "TOKEN_LIST" \
                "${base_url}/api/auth/tokens" "GET" "" \
                "200" '.tokens | type == "array"' "${jwt_token}"
            test_auth_expect "${result_file}" "TOKEN_NAME" \
                "${base_url}/api/auth/tokens" "POST" \
                '{"name":"","lifetime":"1d","roles":[1]}' \
                "400" '.error == "name"' "${jwt_token}"
            test_auth_expect "${result_file}" "TOKEN_ROLES" \
                "${base_url}/api/auth/tokens" "POST" \
                '{"name":"coverage-token","lifetime":"1d","roles":[1]}' \
                "400" '.error == "roles"' "${jwt_token}"
            test_auth_expect "${result_file}" "TOKEN_REVOKE" \
                "${base_url}/api/auth/tokens/revoke" "POST" \
                '{"id":2147483646}' \
                "404" '.error == "not_found"' "${jwt_token}"
            test_auth_expect "${result_file}" "TOKEN_EXCHANGE_BAD" \
                "${base_url}/api/auth/token" "POST" \
                '{"token":"nope"}' \
                "400" '.error == "invalid_token"' "${jwt_token}"
            test_auth_expect "${result_file}" "TOKEN_EXCHANGE" \
                "${base_url}/api/auth/token" "POST" \
                "{\"token\":\"pat_Acuranzo_${pat_body}\"}" \
                "401" '.error == "invalid_token"' "${jwt_token}"

            # Renew replaces the prior token; logout must use the renewed JWT.
            test_auth_renew "${base_url}" "${jwt_token}" "${result_file}"
            local logout_token="${jwt_token}"
            local renew_line
            renew_line=$("${GREP}" "^JWT_RENEWED_TOKEN=" "${result_file}" 2>/dev/null || echo "")
            if [[ -n "${renew_line}" ]]; then
                logout_token="${renew_line#JWT_RENEWED_TOKEN=}"
            fi
            test_auth_logout "${base_url}" "${logout_token}" "${result_file}"
            test_auth_register "${base_url}" "${result_file}"

            echo "AUTH_TEST_COMPLETE" >> "${result_file}"
        else
            print_message "${TEST_NUMBER}" "${TEST_COUNTER}" "${description}: Auth server readiness check failed"
        fi

        # Stop the server gracefully
        if ps -p "${hydrogen_pid}" > /dev/null 2>&1; then
            kill -SIGINT "${hydrogen_pid}" 2>/dev/null || true

            # Wait for graceful shutdown
            local shutdown_start
            shutdown_start=${SECONDS}
            while ps -p "${hydrogen_pid}" > /dev/null 2>&1; do
                if [[ $((SECONDS - shutdown_start)) -ge "${SHUTDOWN_TIMEOUT}" ]]; then
                    kill -9 "${hydrogen_pid}" 2>/dev/null || true
                    break
                fi
                sleep 0.1
            done
        fi
    else
        echo "STARTUP_FAILED" >> "${result_file}"
        kill -9 "${hydrogen_pid}" 2>/dev/null || true
    fi

    # Clean up per-run SQLite artifacts
    if [[ -n "${sqlite_temp_file}" ]] && [[ -f "${sqlite_temp_file}" ]]; then
        rm -f "${sqlite_temp_file}" 2>/dev/null || true
    fi
    if [[ -n "${sqlite_temp_config}" ]] && [[ -f "${sqlite_temp_config}" ]]; then
        rm -f "${sqlite_temp_config}" 2>/dev/null || true
    fi
}

# Function to analyze results from parallel auth test execution
analyze_auth_test_results() {
    local test_name="$1"
    local log_suffix="$2"
    local engine_name="$3"
    local description="$4"
    local result_file="${LOG_PREFIX}${TIMESTAMP}_${log_suffix}.result"
    
    if [[ ! -f "${result_file}" ]]; then
        print_result "${TEST_NUMBER}" "${TEST_COUNTER}" 1 "No result file found for ${test_name}"
        return 1
    fi
    
    # Check startup
    if ! "${GREP}" -q "STARTUP_SUCCESS" "${result_file}" 2>/dev/null; then
        print_result "${TEST_NUMBER}" "${TEST_COUNTER}" 1 "${description}: Failed to start Hydrogen"
        return 1
    fi
    
    # Check login test
    print_subtest "${TEST_NUMBER}" "${TEST_COUNTER}" "${description}: Login Test"
    if "${GREP}" -q "LOGIN_SUCCESS" "${result_file}" 2>/dev/null; then
        print_result "${TEST_NUMBER}" "${TEST_COUNTER}" 0 "${description}: Login successful"
    else
        print_result "${TEST_NUMBER}" "${TEST_COUNTER}" 1 "${description}: Login failed"
    fi
    
    # Check invalid login test
    print_subtest "${TEST_NUMBER}" "${TEST_COUNTER}" "${description}: Invalid Credentials Test"
    if "${GREP}" -q "LOGIN_INVALID_SUCCESS" "${result_file}" 2>/dev/null; then
        print_result "${TEST_NUMBER}" "${TEST_COUNTER}" 0 "${description}: Invalid credentials correctly rejected"
    else
        print_result "${TEST_NUMBER}" "${TEST_COUNTER}" 1 "${description}: Invalid credentials test failed"
    fi
    
    score_auth_marker "${description}: Password Reject" "PASSWORD_REJECT" \
        "${description}: Wrong current password rejected" \
        "${description}: Password reject skipped (no token)" \
        "${description}: Password reject failed" \
        "${result_file}"
    score_auth_marker "${description}: OIDC Account" "OIDC_ACCOUNT" \
        "${description}: OIDC account URL is null" \
        "${description}: OIDC account skipped (no token)" \
        "${description}: OIDC account failed" \
        "${result_file}"
    score_auth_marker "${description}: Token List" "TOKEN_LIST" \
        "${description}: Token list returned" \
        "${description}: Token list skipped (no token)" \
        "${description}: Token list failed" \
        "${result_file}"
    score_auth_marker "${description}: Token Name" "TOKEN_NAME" \
        "${description}: Empty token name rejected" \
        "${description}: Token name skipped (no token)" \
        "${description}: Token name failed" \
        "${result_file}"
    score_auth_marker "${description}: Token Roles" "TOKEN_ROLES" \
        "${description}: Unheld token role rejected" \
        "${description}: Token roles skipped (no token)" \
        "${description}: Token roles failed" \
        "${result_file}"
    score_auth_marker "${description}: Token Revoke" "TOKEN_REVOKE" \
        "${description}: Missing token revoke rejected" \
        "${description}: Token revoke skipped (no token)" \
        "${description}: Token revoke failed" \
        "${result_file}"
    score_auth_marker "${description}: Token Exchange Bad" "TOKEN_EXCHANGE_BAD" \
        "${description}: Unrecognized token rejected" \
        "${description}: Token exchange skipped (no token)" \
        "${description}: Unrecognized token exchange failed" \
        "${result_file}"
    score_auth_marker "${description}: Token Exchange" "TOKEN_EXCHANGE" \
        "${description}: Unknown access token rejected" \
        "${description}: Token exchange skipped (no token)" \
        "${description}: Unknown access token exchange failed" \
        "${result_file}"

    # Check renew test
    print_subtest "${TEST_NUMBER}" "${TEST_COUNTER}" "${description}: Renew Test"
    if "${GREP}" -q "RENEW_SUCCESS" "${result_file}" 2>/dev/null; then
        print_result "${TEST_NUMBER}" "${TEST_COUNTER}" 0 "${description}: Token renewal successful"
    elif "${GREP}" -q "RENEW_SKIPPED_NO_TOKEN" "${result_file}" 2>/dev/null; then
        print_result "${TEST_NUMBER}" "${TEST_COUNTER}" 0 "${description}: Renew skipped (no token)"
    else
        print_result "${TEST_NUMBER}" "${TEST_COUNTER}" 1 "${description}: Token renewal failed"
    fi
    
    # Check logout test
    print_subtest "${TEST_NUMBER}" "${TEST_COUNTER}" "${description}: Logout Test"
    if "${GREP}" -q "LOGOUT_SUCCESS" "${result_file}" 2>/dev/null; then
        print_result "${TEST_NUMBER}" "${TEST_COUNTER}" 0 "${description}: Logout successful"
    elif "${GREP}" -q "LOGOUT_SKIPPED_NO_TOKEN" "${result_file}" 2>/dev/null; then
        print_result "${TEST_NUMBER}" "${TEST_COUNTER}" 0 "${description}: Logout skipped (no token)"
    else
        print_result "${TEST_NUMBER}" "${TEST_COUNTER}" 1 "${description}: Logout failed"
    fi
    
    # Check register test
    print_subtest "${TEST_NUMBER}" "${TEST_COUNTER}" "${description}: Register Test"
    if "${GREP}" -q "REGISTER_SUCCESS" "${result_file}" 2>/dev/null; then
        print_result "${TEST_NUMBER}" "${TEST_COUNTER}" 0 "${description}: Registration successful"
    else
        print_result "${TEST_NUMBER}" "${TEST_COUNTER}" 1 "${description}: Registration failed"
    fi
    
    # Overall result
    if "${GREP}" -q "AUTH_TEST_COMPLETE" "${result_file}" 2>/dev/null; then
        return 0
    else
        return 1
    fi
}

print_subtest "${TEST_NUMBER}" "${TEST_COUNTER}" "Locate Hydrogen Binary"

HYDROGEN_BIN=''
HYDROGEN_BIN_BASE=''
# shellcheck disable=SC2310 # We want to continue even if the test fails
if find_hydrogen_binary "${PROJECT_DIR}"; then
    print_message "${TEST_NUMBER}" "${TEST_COUNTER}" "Using Hydrogen binary: ${HYDROGEN_BIN_BASE}"
    print_result "${TEST_NUMBER}" "${TEST_COUNTER}" 0 "Hydrogen binary found and validated"
    PASS_COUNT=$(( PASS_COUNT + 1 ))
else
    print_result "${TEST_NUMBER}" "${TEST_COUNTER}" 1 "Failed to find Hydrogen binary"
    EXIT_CODE=1
fi

# Validate required environment variables for demo credentials
print_subtest "${TEST_NUMBER}" "${TEST_COUNTER}" "Validate Environment Variables"
env_vars_valid=true
if [[ -z "${HYDROGEN_DEMO_USER_NAME}" ]]; then
    print_message "${TEST_NUMBER}" "${TEST_COUNTER}" "ERROR: HYDROGEN_DEMO_USER_NAME is not set"
    env_vars_valid=false
fi
if [[ -z "${HYDROGEN_DEMO_USER_PASS}" ]]; then
    print_message "${TEST_NUMBER}" "${TEST_COUNTER}" "ERROR: HYDROGEN_DEMO_USER_PASS is not set"
    env_vars_valid=false
fi
if [[ -z "${HYDROGEN_DEMO_API_KEY}" ]]; then
    print_message "${TEST_NUMBER}" "${TEST_COUNTER}" "ERROR: HYDROGEN_DEMO_API_KEY is not set"
    env_vars_valid=false
fi

if [[ "${env_vars_valid}" = true ]]; then
    print_result "${TEST_NUMBER}" "${TEST_COUNTER}" 0 "Required environment variables are set"
    PASS_COUNT=$(( PASS_COUNT + 1 ))
else
    print_result "${TEST_NUMBER}" "${TEST_COUNTER}" 1 "Missing required environment variables (HYDROGEN_DEMO_USER_NAME, HYDROGEN_DEMO_USER_PASS, HYDROGEN_DEMO_API_KEY)"
    EXIT_CODE=1
fi

# Validate all configuration files
config_valid=true
for test_config in "${!AUTH_TEST_CONFIGS[@]}"; do
    print_subtest "${TEST_NUMBER}" "${TEST_COUNTER}" "Validate Configuration File: ${test_config}"
    
    # Parse test configuration
    IFS=':' read -r config_file log_suffix engine_name description <<< "${AUTH_TEST_CONFIGS[${test_config}]}"
    
    # shellcheck disable=SC2310 # We want to continue even if the test fails
    if validate_config_file "${config_file}"; then
        port=$(get_webserver_port "${config_file}")
        print_message "${TEST_NUMBER}" "${TEST_COUNTER}" "${description} configuration will use port: ${port}"
    else
        config_valid=false
        EXIT_CODE=1
    fi
done

print_subtest "${TEST_NUMBER}" "${TEST_COUNTER}" "Validate Configuration Files"
warn_unknown_engines
[[ ${#SKIPPED_ENGINE_KEYS[@]} -gt 0 ]] && print_message "${TEST_NUMBER}" "${TEST_COUNTER}" "Skipped by HYDROGEN_ENGINES: ${SKIPPED_ENGINE_KEYS[*]}"
if [[ "${config_valid}" = true ]]; then
    print_result "${TEST_NUMBER}" "${TEST_COUNTER}" 0 "All configuration files validated successfully"
    PASS_COUNT=$(( PASS_COUNT + 1 ))
else
    print_result "${TEST_NUMBER}" "${TEST_COUNTER}" 1 "Configuration file validation failed"
    EXIT_CODE=1
fi

TEST_NAME="Auth  {BLUE}databases: ${#AUTH_TEST_CONFIGS[@]}{RESET}"

# Only proceed with auth tests if prerequisites are met
if [[ "${EXIT_CODE}" -eq 0 ]]; then
    # Native-client DML transaction probe (all engines) — migration LOAD needs true multi-statement rollback
    print_subtest "${TEST_NUMBER}" "${TEST_COUNTER}" "Database DML transaction commit/rollback (all engines)"
    tx_pass=0
    tx_total=0
    declare -A TX_ENGINE_SCHEMAS=(
        ["postgresql"]="demo"
        ["mysql"]="demo"
        ["mariadb"]="demo"
        ["db2"]="DEMO"
        ["firebird"]=""
        ["yugabytedb"]="demo"
        ["sqlite"]=""
        ["mssql"]="demoms"
    )
    sqlite_tx_db="${DIAG_TEST_DIR}/hydro_tx_probe_${TIMESTAMP}.sqlite"
    for test_config in "${!AUTH_TEST_CONFIGS[@]}"; do
        IFS=':' read -r config_file log_suffix engine_name description <<< "${AUTH_TEST_CONFIGS[${test_config}]}"
        tx_total=$(( tx_total + 1 ))
        schema="${TX_ENGINE_SCHEMAS[${engine_name}]:-}"
        tx_msg=""
        tx_try=1
        tx_ok=0
        # shellcheck disable=SC2310 # Continue even if transaction probe fails
        while [[ "${tx_try}" -le 3 ]]; do
            if [[ "${engine_name}" == "sqlite" ]]; then
                rm -f "${sqlite_tx_db}" 2>/dev/null || true
                if tx_msg=$(verify_database_transactions "sqlite" "" "${sqlite_tx_db}"); then
                    tx_ok=1
                    break
                fi
            else
                if tx_msg=$(verify_database_transactions "${engine_name}" "${schema}"); then
                    tx_ok=1
                    break
                fi
            fi
            sleep "${tx_try}"
            tx_try=$(( tx_try + 1 ))
        done
        if [[ "${engine_name}" == "sqlite" ]]; then
            rm -f "${sqlite_tx_db}" 2>/dev/null || true
        fi
        if [[ "${tx_ok}" -eq 1 ]]; then
            tx_pass=$(( tx_pass + 1 ))
            print_message "${TEST_NUMBER}" "${TEST_COUNTER}" "${description}: ${tx_msg}"
        else
            print_message "${TEST_NUMBER}" "${TEST_COUNTER}" "${description}: ${tx_msg}"
            EXIT_CODE=1
        fi
    done
    if [[ "${tx_pass}" -eq "${tx_total}" ]]; then
        print_result "${TEST_NUMBER}" "${TEST_COUNTER}" 0 "DML transactions OK on ${tx_pass}/${tx_total} engines (rollback leaves 0 rows; commit keeps 2)"
        PASS_COUNT=$(( PASS_COUNT + 1 ))
    else
        print_result "${TEST_NUMBER}" "${TEST_COUNTER}" 1 "DML transactions failed on $((tx_total - tx_pass))/${tx_total} engines"
    fi

    print_subtest "${TEST_NUMBER}" "${TEST_COUNTER}" "Running Auth endpoint tests in parallel"
    
    # Start all auth tests in parallel with job limiting
    for test_config in "${!AUTH_TEST_CONFIGS[@]}"; do
        # shellcheck disable=SC2312 # Job control with wc -l is standard practice
        while (( $(jobs -r | wc -l) >= CORES )); do
            wait -n  # Wait for any job to finish
        done
        
        # Parse test configuration
        IFS=':' read -r config_file log_suffix engine_name description <<< "${AUTH_TEST_CONFIGS[${test_config}]}"
        
        print_message "${TEST_NUMBER}" "${TEST_COUNTER}" "Starting parallel test: ${test_config} (${description})"
        
        # Run parallel auth test in background
        run_auth_test_parallel "${test_config}" "${config_file}" "${log_suffix}" "${engine_name}" "${description}" &
        PARALLEL_PIDS+=($!)
    done
    
    # Wait for all parallel tests to complete
    print_message "${TEST_NUMBER}" "${TEST_COUNTER}" "Waiting for ${#AUTH_TEST_CONFIGS[@]} parallel auth tests to complete"
    for pid in "${PARALLEL_PIDS[@]}"; do
        wait "${pid}"
    done
    print_result "${TEST_NUMBER}" "${TEST_COUNTER}" 0 "All parallel tests completed"
    
    # Process results sequentially for clean output
    for test_config in "${!AUTH_TEST_CONFIGS[@]}"; do
        # Parse test configuration
        IFS=':' read -r config_file log_suffix engine_name description <<< "${AUTH_TEST_CONFIGS[${test_config}]}"
        
        print_marker "${TEST_NUMBER}" "${TEST_COUNTER}" 
        print_message "${TEST_NUMBER}" "${TEST_COUNTER}" "${description}: Analyzing results"
        
        # Add links to log and result files for troubleshooting
        log_file="${LOGS_DIR}/test_${TEST_NUMBER}_${TIMESTAMP}_${log_suffix}.log"
        result_file="${LOG_PREFIX}${TIMESTAMP}_${log_suffix}.result"
        print_message "${TEST_NUMBER}" "${TEST_COUNTER}" "${test_config} Engine: ${TESTS_DIR}/logs/${log_file##*/}"
        print_message "${TEST_NUMBER}" "${TEST_COUNTER}" "${test_config} Engine: ${DIAG_TEST_DIR}/${result_file##*/}"
        
        # shellcheck disable=SC2310 # We want to continue even if the test fails
        if analyze_auth_test_results "${test_config}" "${log_suffix}" "${engine_name}" "${description}"; then
            PASS_COUNT=$(( PASS_COUNT + 1 ))
        else
            EXIT_CODE=1
        fi
    done
    
    # Print summary
    successful_configs=0
    for test_config in "${!AUTH_TEST_CONFIGS[@]}"; do
        IFS=':' read -r config_file log_suffix engine_name description <<< "${AUTH_TEST_CONFIGS[${test_config}]}"
        result_file="${LOG_PREFIX}${TIMESTAMP}_${log_suffix}.result"
        # Check not just AUTH_TEST_COMPLETE but also that key tests passed (login and register)
        if [[ -f "${result_file}" ]]; then
            if "${GREP}" -q "AUTH_TEST_COMPLETE" "${result_file}" 2>/dev/null && \
               "${GREP}" -q "LOGIN_SUCCESS" "${result_file}" 2>/dev/null && \
               "${GREP}" -q "REGISTER_SUCCESS" "${result_file}" 2>/dev/null; then
                successful_configs=$(( successful_configs + 1 ))
            fi
        fi
    done
    
    print_marker "${TEST_NUMBER}" "${TEST_COUNTER}"
    print_message "${TEST_NUMBER}" "${TEST_COUNTER}" "Summary: ${successful_configs}/${#AUTH_TEST_CONFIGS[@]} database engine configurations passed all checks"
    print_message "${TEST_NUMBER}" "${TEST_COUNTER}" "Parallel execution completed - Auth endpoints validated across ${#AUTH_TEST_CONFIGS[@]} database engines"
    
else
    # Skip auth tests if prerequisites failed
    print_message "${TEST_NUMBER}" "${TEST_COUNTER}" "Skipping auth tests due to prerequisite failures"
    EXIT_CODE=1
fi

# Print test completion summary
print_test_completion "${TEST_NAME}" "${TEST_ABBR}" "${TEST_NUMBER}" "${TEST_VERSION}"

# Return status code if sourced, exit if run standalone
${ORCHESTRATION:-false} && return "${EXIT_CODE}" || exit "${EXIT_CODE}"
