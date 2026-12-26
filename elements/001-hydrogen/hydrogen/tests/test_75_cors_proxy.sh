#!/usr/bin/env bash

# Test: CORS proxy
# One Hydrogen process and one SQLite copy. A mailadmin JWT fetches the
# Font Awesome favicon and is refused a Font Awesome SVG.

# FUNCTIONS
# cors_result()
# cors_http()
# cors_api_url()
# cors_login()
# cors_error_is()
# cors_header_value()
# cors_ico_magic()
# cors_wait_ready()
# cors_stop()
# cors_cleanup_files()

# CHANGELOG
# 1.0.0 - 2026-12-25 - Initial blackbox for GET /api/cors/fetch

set -euo pipefail

# Test configuration
TEST_NAME="CORS Proxy"
TEST_ABBR="CRP"
TEST_NUMBER="75"
TEST_COUNTER=0
TEST_VERSION="1.0.0"

# shellcheck source=tests/lib/framework.sh # Reference framework directly
[[ -n "${FRAMEWORK_GUARD:-}" ]] || source "$(dirname "${BASH_SOURCE[0]}")/lib/framework.sh"
setup_test_environment

CONFIG_TEMPLATE="${SCRIPT_DIR}/configs/hydrogen_test_75_sqlite.json"
BASELINE_SQLITE="${SCRIPT_DIR}/artifacts/database/sqlite/hydrodemo.sqlite"
FA_ICON_URL="https://fontawesome.com/favicon.ico"
FA_SVG_URL="https://ka-f.fontawesome.com/releases/v6.7.2/svgs/solid/house.svg"
CORS_MAX_BYTES=26214400
STARTUP_TIMEOUT=60
SHUTDOWN_TIMEOUT=15
SHUTDOWN_ACTIVITY_TIMEOUT=5
READY_TIMEOUT=180
CURL_MAX_TIME=70

EXIT_CODE=0
HYDROGEN_PID=""
SERVER_LOG=""
JWT_TOKEN=""
SQLITE_COPY=""
CONFIG_WRITER=""
RESULT_DIR=""
WEB_PORT=""

cors_result() {
    local code="$1"
    local detail="$2"
    if [[ "${code}" -ne 0 ]]; then
        EXIT_CODE=1
    fi
    print_result "${TEST_NUMBER}" "${TEST_COUNTER}" "${code}" "${detail}"
}

cors_http() {
    local method="$1"
    local url="$2"
    local outfile="$3"
    local hdrfile="$4"
    local auth="${5:-}"
    local status
    local -a args
    args=(-sS -X "${method}" -D "${hdrfile}" -o "${outfile}" -w '%{http_code}'
        --connect-timeout 10 --max-time "${CURL_MAX_TIME}")
    if [[ -n "${auth}" ]]; then
        args+=(-H "Authorization: Bearer ${auth}")
    fi
    status=$(curl "${args[@]}" "${url}" 2>/dev/null || true)
    printf '%s' "${status:-000}"
}

cors_api_url() {
    local target="$1"
    local encoded
    encoded=$(jq -rn --arg u "${target}" '$u|@uri')
    printf '%s' "http://127.0.0.1:${WEB_PORT}/api/cors/fetch?url=${encoded}"
}

cors_login() {
    local base_url="$1"
    local outfile="$2"
    local body status token
    body=$(jq -n \
        --arg login_id "${HYDROGEN_MAILADMIN_NAME}" \
        --arg password "${HYDROGEN_MAILADMIN_PASS}" \
        --arg api_key "${HYDROGEN_DEMO_API_KEY}" \
        '{database: "Acuranzo", login_id: $login_id, password: $password, api_key: $api_key, tz: "America/Vancouver"}')
    status=$(curl -sS -o "${outfile}" -w '%{http_code}' \
        -H "Content-Type: application/json" \
        --data-binary "${body}" \
        --connect-timeout 10 --max-time "${CURL_MAX_TIME}" \
        "${base_url}/api/auth/login" 2>/dev/null || true)
    if [[ "${status}" != "200" ]]; then
        printf ''
        return 1
    fi
    token=$(jq -r '.token // empty' "${outfile}")
    if [[ -z "${token}" ]]; then
        printf ''
        return 1
    fi
    printf '%s' "${token}"
}

cors_error_is() {
    local file="$1"
    local expect_error="$2"
    local expect_message="${3:-}"
    local got_success got_error got_message
    got_success=$(jq -r '.success | tostring' "${file}" 2>/dev/null || true)
    got_error=$(jq -r '.error // empty' "${file}" 2>/dev/null || true)
    if [[ "${got_success}" != "false" || "${got_error}" != "${expect_error}" ]]; then
        return 1
    fi
    if [[ -n "${expect_message}" ]]; then
        got_message=$(jq -r '.message // empty' "${file}" 2>/dev/null || true)
        [[ "${got_message}" == "${expect_message}" ]]
        return
    fi
    return 0
}

cors_header_value() {
    local file="$1"
    local name="$2"
    awk -v key="${name}" 'BEGIN { IGNORECASE = 1 }
        {
            line = $0
            sub(/\r$/, "", line)
            colon = index(line, ":")
            if (colon < 2) {
                next
            }
            hdr = substr(line, 1, colon - 1)
            gsub(/^[ \t]+|[ \t]+$/, "", hdr)
            if (tolower(hdr) == tolower(key)) {
                value = substr(line, colon + 1)
                gsub(/^[ \t]+|[ \t]+$/, "", value)
                print value
                exit
            }
        }' "${file}"
}

cors_ico_magic() {
    local path="$1"
    local hex
    hex=$(od -An -tx1 -N 4 "${path}")
    hex="${hex//[[:space:]]/}"
    [[ "${hex}" == "00000100" ]]
}

cors_wait_ready() {
    local log_file="$1"
    local start_time
    start_time=${SECONDS}
    while [[ $((SECONDS - start_time)) -lt "${READY_TIMEOUT}" ]]; do
        if "${GREP}" -q "READY FOR REQUESTS" "${log_file}" 2>/dev/null; then
            return 0
        fi
        sleep 0.1
    done
    return 1
}

cors_stop() {
    if [[ -z "${HYDROGEN_PID}" ]]; then
        return 0
    fi
    print_subtest "${TEST_NUMBER}" "${TEST_COUNTER}" "Stop Hydrogen"
    # shellcheck disable=SC2310 # Score the shutdown, then clear the PID
    if stop_hydrogen "${HYDROGEN_PID}" "${SERVER_LOG}" "${SHUTDOWN_TIMEOUT}" "${SHUTDOWN_ACTIVITY_TIMEOUT}" "${DIAG_TEST_DIR}"; then
        cors_result 0 "Server stopped"
    else
        cors_result 1 "Server shutdown failed"
    fi
    HYDROGEN_PID=""
}

cors_cleanup_files() {
    if [[ -n "${SQLITE_COPY}" ]]; then
        rm -f "${SQLITE_COPY}" "${SQLITE_COPY}-wal" "${SQLITE_COPY}-shm"
    fi
    if [[ -n "${CONFIG_WRITER}" ]]; then
        rm -f "${CONFIG_WRITER}"
    fi
}

print_subtest "${TEST_NUMBER}" "${TEST_COUNTER}" "Prerequisites"
if [[ -z "${PAYLOAD_KEY:-}" || -z "${HYDROGEN_DEMO_JWT_KEY:-}" || -z "${HYDROGEN_DEMO_API_KEY:-}" || -z "${HYDROGEN_MAILADMIN_NAME:-}" || -z "${HYDROGEN_MAILADMIN_PASS:-}" ]]; then
    cors_result 1 "Missing PAYLOAD_KEY, JWT, API key, or mailadmin credentials"
elif [[ ! -f "${BASELINE_SQLITE}" || ! -f "${CONFIG_TEMPLATE}" ]]; then
    cors_result 1 "Missing SQLite fixture or the config template"
else
    # shellcheck disable=SC2310 # Continue after a missing binary
    if find_hydrogen_binary "${PROJECT_DIR}"; then
        cors_result 0 "Binary ${HYDROGEN_BIN_BASE}"
    else
        cors_result 1 "Hydrogen binary not found"
    fi
fi

if [[ "${EXIT_CODE}" -eq 0 ]]; then
    print_subtest "${TEST_NUMBER}" "${TEST_COUNTER}" "Prepare SQLite copy"
    SQLITE_COPY="${DIAG_TEST_DIR}/hydrodemo_${TIMESTAMP}.sqlite"
    CONFIG_WRITER="${DIAG_TEST_DIR}/hydrogen_test_75.json"
    RESULT_DIR="${DIAG_TEST_DIR}/responses"
    WEB_PORT=$(jq -r '.WebServer.Port' "${CONFIG_TEMPLATE}")
    copy_ok=0
    if mkdir -p "${RESULT_DIR}" && cp "${BASELINE_SQLITE}" "${SQLITE_COPY}"; then
        if [[ -f "${BASELINE_SQLITE}-wal" ]]; then
            cp "${BASELINE_SQLITE}-wal" "${SQLITE_COPY}-wal"
        fi
        if [[ -f "${BASELINE_SQLITE}-shm" ]]; then
            cp "${BASELINE_SQLITE}-shm" "${SQLITE_COPY}-shm"
        fi
        copy_ok=1
    fi
    if [[ "${copy_ok}" -eq 1 ]] && \
        jq --arg db "${SQLITE_COPY}" '.Databases.Connections[0].Database = $db' \
            "${CONFIG_TEMPLATE}" > "${CONFIG_WRITER}" && \
        [[ "${WEB_PORT}" == "15760" ]]; then
        cors_result 0 "SQLite copy on port ${WEB_PORT}"
    else
        cors_result 1 "Could not prepare the SQLite copy"
    fi
fi

if [[ "${EXIT_CODE}" -eq 0 ]]; then
    print_subtest "${TEST_NUMBER}" "${TEST_COUNTER}" "Start Hydrogen"
    SERVER_LOG="${LOGS_DIR}/test_${TEST_NUMBER}_${TIMESTAMP}.log"
    temp_pid_var="HYDROGEN_PID_75"
    # shellcheck disable=SC2310 # Score startup, then keep going to the shutdown
    if start_hydrogen_with_pid "${CONFIG_WRITER}" "${SERVER_LOG}" "${STARTUP_TIMEOUT}" "${HYDROGEN_BIN}" "${temp_pid_var}"; then
        HYDROGEN_PID=$(eval "echo \${${temp_pid_var}}")
        cors_result 0 "Server started PID ${HYDROGEN_PID}"
    else
        cors_result 1 "Server failed to start"
    fi
fi

if [[ "${EXIT_CODE}" -eq 0 ]]; then
    print_subtest "${TEST_NUMBER}" "${TEST_COUNTER}" "Wait for HTTP ready"
    # shellcheck disable=SC2310 # Score the readiness check
    if wait_for_server_ready "http://127.0.0.1:${WEB_PORT}"; then
        cors_result 0 "HTTP ready on ${WEB_PORT}"
    else
        cors_result 1 "HTTP not ready on ${WEB_PORT}"
    fi
fi

if [[ "${EXIT_CODE}" -eq 0 ]]; then
    print_subtest "${TEST_NUMBER}" "${TEST_COUNTER}" "Wait for READY FOR REQUESTS"
    # shellcheck disable=SC2310 # Score the log wait
    if cors_wait_ready "${SERVER_LOG}"; then
        cors_result 0 "Database ready"
    else
        cors_result 1 "READY FOR REQUESTS not seen"
    fi
fi

if [[ "${EXIT_CODE}" -eq 0 ]]; then
    print_subtest "${TEST_NUMBER}" "${TEST_COUNTER}" "Acquire mailadmin JWT"
    login_file="${RESULT_DIR}/login.json"
    # shellcheck disable=SC2310 # A failed login is the subtest result
    if JWT_TOKEN=$(cors_login "http://127.0.0.1:${WEB_PORT}" "${login_file}"); then
        cors_result 0 "mailadmin JWT acquired"
    else
        cors_result 1 "mailadmin login failed"
    fi
fi

if [[ "${EXIT_CODE}" -eq 0 ]]; then
    print_subtest "${TEST_NUMBER}" "${TEST_COUNTER}" "Missing JWT is rejected"
    status=$(cors_http GET "http://127.0.0.1:${WEB_PORT}/api/cors/fetch" \
        "${RESULT_DIR}/no_jwt.json" "${RESULT_DIR}/no_jwt.hdr")
    # shellcheck disable=SC2310 # The JSON check is the assertion
    if [[ "${status}" == "401" ]] && cors_error_is "${RESULT_DIR}/no_jwt.json" \
        "Authentication required - include Authorization: Bearer <token> header"; then
        cors_result 0 "GET without a JWT returned 401"
    else
        cors_result 1 "GET without a JWT returned ${status}"
    fi
fi

if [[ "${EXIT_CODE}" -eq 0 ]]; then
    print_subtest "${TEST_NUMBER}" "${TEST_COUNTER}" "POST is rejected"
    status=$(cors_http POST "http://127.0.0.1:${WEB_PORT}/api/cors/fetch" \
        "${RESULT_DIR}/post.json" "${RESULT_DIR}/post.hdr" "${JWT_TOKEN}")
    # shellcheck disable=SC2310 # The JSON check is the assertion
    if [[ "${status}" == "405" ]] && cors_error_is "${RESULT_DIR}/post.json" \
        "Method not allowed" "Only GET requests are supported"; then
        cors_result 0 "POST returned 405"
    else
        cors_result 1 "POST returned ${status}"
    fi
fi

if [[ "${EXIT_CODE}" -eq 0 ]]; then
    print_subtest "${TEST_NUMBER}" "${TEST_COUNTER}" "Plain HTTP target is rejected"
    request_url=$(cors_api_url "http://1.1.1.1/")
    status=$(cors_http GET "${request_url}" "${RESULT_DIR}/http.json" "${RESULT_DIR}/http.hdr" "${JWT_TOKEN}")
    # shellcheck disable=SC2310 # The JSON check is the assertion
    if [[ "${status}" == "400" ]] && cors_error_is "${RESULT_DIR}/http.json" \
        "Bad URL" "The url parameter must be an https URL"; then
        cors_result 0 "http URL returned 400"
    else
        cors_result 1 "http URL returned ${status}"
    fi
fi

if [[ "${EXIT_CODE}" -eq 0 ]]; then
    print_subtest "${TEST_NUMBER}" "${TEST_COUNTER}" "Loopback target is rejected"
    request_url=$(cors_api_url "https://127.0.0.1/")
    status=$(cors_http GET "${request_url}" "${RESULT_DIR}/loop.json" "${RESULT_DIR}/loop.hdr" "${JWT_TOKEN}")
    # shellcheck disable=SC2310 # The JSON check is the assertion
    if [[ "${status}" == "403" ]] && cors_error_is "${RESULT_DIR}/loop.json" \
        "Blocked target" "The target address is not allowed"; then
        cors_result 0 "127.0.0.1 returned 403"
    else
        cors_result 1 "127.0.0.1 returned ${status}"
    fi
fi

if [[ "${EXIT_CODE}" -eq 0 ]]; then
    print_subtest "${TEST_NUMBER}" "${TEST_COUNTER}" "Metadata address is rejected"
    request_url=$(cors_api_url "https://169.254.169.254/")
    status=$(cors_http GET "${request_url}" "${RESULT_DIR}/meta.json" "${RESULT_DIR}/meta.hdr" "${JWT_TOKEN}")
    # shellcheck disable=SC2310 # The JSON check is the assertion
    if [[ "${status}" == "403" ]] && cors_error_is "${RESULT_DIR}/meta.json" \
        "Blocked target" "The target address is not allowed"; then
        cors_result 0 "169.254.169.254 returned 403"
    else
        cors_result 1 "169.254.169.254 returned ${status}"
    fi
fi

if [[ "${EXIT_CODE}" -eq 0 ]]; then
    print_subtest "${TEST_NUMBER}" "${TEST_COUNTER}" "Font Awesome SVG is refused"
    request_url=$(cors_api_url "${FA_SVG_URL}")
    status=$(cors_http GET "${request_url}" "${RESULT_DIR}/svg.json" "${RESULT_DIR}/svg.hdr" "${JWT_TOKEN}")
    # shellcheck disable=SC2310 # The JSON check is the assertion
    if [[ "${status}" == "415" ]] && cors_error_is "${RESULT_DIR}/svg.json" \
        "Unsupported media type" "Only images and PDF are allowed"; then
        cors_result 0 "SVG returned 415"
    else
        detail=$(jq -c '.' "${RESULT_DIR}/svg.json" 2>/dev/null || true)
        print_message "${TEST_NUMBER}" "${TEST_COUNTER}" "status=${status} body=${detail}"
        cors_result 1 "Font Awesome SVG returned ${status}"
    fi
fi

if [[ "${EXIT_CODE}" -eq 0 ]]; then
    print_subtest "${TEST_NUMBER}" "${TEST_COUNTER}" "Font Awesome favicon is fetched"
    request_url=$(cors_api_url "${FA_ICON_URL}")
    status=$(cors_http GET "${request_url}" "${RESULT_DIR}/icon.bin" "${RESULT_DIR}/icon.hdr" "${JWT_TOKEN}")
    ctype=$(cors_header_value "${RESULT_DIR}/icon.hdr" "Content-Type")
    nosniff=$(cors_header_value "${RESULT_DIR}/icon.hdr" "X-Content-Type-Options")
    csp=$(cors_header_value "${RESULT_DIR}/icon.hdr" "Content-Security-Policy")
    cache=$(cors_header_value "${RESULT_DIR}/icon.hdr" "Cache-Control")
    vary=$(cors_header_value "${RESULT_DIR}/icon.hdr" "Vary")
    icon_size=$(stat -c%s "${RESULT_DIR}/icon.bin" 2>/dev/null || echo 0)
    # shellcheck disable=SC2310 # The magic check is the assertion
    if [[ "${status}" == "200" && "${ctype}" == "image/vnd.microsoft.icon" && \
        "${nosniff}" == "nosniff" && "${csp}" == "default-src 'none'; sandbox" && \
        "${cache}" == "private, no-store" && "${vary}" == "Authorization" && \
        "${icon_size}" -ge 16 && "${icon_size}" -le "${CORS_MAX_BYTES}" ]] && \
        cors_ico_magic "${RESULT_DIR}/icon.bin"; then
        cors_result 0 "favicon.ico ${icon_size} bytes, image/vnd.microsoft.icon"
    else
        print_message "${TEST_NUMBER}" "${TEST_COUNTER}" \
            "status=${status} type=${ctype} nosniff=${nosniff} csp=${csp} cache=${cache} vary=${vary} size=${icon_size}"
        cors_result 1 "Font Awesome favicon was not returned"
    fi
fi

if [[ "${EXIT_CODE}" -eq 0 ]]; then
    print_subtest "${TEST_NUMBER}" "${TEST_COUNTER}" "Server log omits the target path"
    if "${GREP}" -q -F 'favicon.ico' "${SERVER_LOG}" || "${GREP}" -q -F 'house.svg' "${SERVER_LOG}"; then
        cors_result 1 "The server log contains a target path"
    else
        cors_result 0 "The log does not name favicon.ico or house.svg"
    fi
fi

cors_stop
cors_cleanup_files

print_test_completion "${TEST_NAME}" "${TEST_ABBR}" "${TEST_NUMBER}" "${TEST_VERSION}"

# Return status code if sourced, exit if run standalone
${ORCHESTRATION:-false} && return "${EXIT_CODE}" || exit "${EXIT_CODE}"
