#!/usr/bin/env bash

# Test: Blob REST
# One Hydrogen process and one fresh SQLite copy prove probe, put, get,
# info, and reconcile against a real archive directory. The same process
# then reports usage, accepts one signed upload, and imports a public PNG.
# A second launch on the same port uses empty WriteRoles and must refuse PUT.

# FUNCTIONS
# blob_result()
# blob_http()
# blob_sha256()
# blob_file_size()
# blob_object_path()
# blob_object_count()
# blob_jwt_roles()
# blob_role_listed()
# blob_flip_last_byte()
# blob_login()
# blob_wait_ready()
# blob_stop_current()
# blob_put_file()
# blob_coverage_exercise() in tests/lib/blob_coverage.sh

# CHANGELOG
# 1.0.4 - 2026-12-31 - Justify the blob coverage source directive
# 1.0.3 - 2027-01-01 - Usage, signed upload, and URL import after reconcile
# 1.0.2 - 2026-12-15 - Reconcile reports the deleted PNG and omits the 3MF
# 1.0.1 - 2026-12-14 - Read created false; jq // treats false as empty
# 1.0.0 - 2026-12-14 - Initial blackbox for blob probe, put, get, and info

set -euo pipefail

# Test configuration
TEST_NAME="Blob REST"
TEST_ABBR="BLB"
TEST_NUMBER="74"
TEST_COUNTER=0
TEST_VERSION="1.0.4"

# shellcheck source=tests/lib/framework.sh # Reference framework directly
[[ -n "${FRAMEWORK_GUARD:-}" ]] || source "$(dirname "${BASH_SOURCE[0]}")/lib/framework.sh"
setup_test_environment

# shellcheck source=tests/lib/blob_coverage.sh # Coverage cases sourced after setup
source "$(dirname "${BASH_SOURCE[0]}")/lib/blob_coverage.sh"

CONFIG_TEMPLATE="${SCRIPT_DIR}/configs/hydrogen_test_74_sqlite.json"
BASELINE_SQLITE="${SCRIPT_DIR}/artifacts/database/sqlite/hydrodemo.sqlite"
PNG_FILE="${SCRIPT_DIR}/artifacts/images/sample.png"
THREEMF_FILE="${SCRIPT_DIR}/artifacts/uploads/3DBenchy.3mf"
STARTUP_TIMEOUT=60
SHUTDOWN_TIMEOUT=15
SHUTDOWN_ACTIVITY_TIMEOUT=5
READY_TIMEOUT=180
CURL_MAX_TIME=120
WEB_PORT=15750

EXIT_CODE=0
HYDROGEN_PID=""
SERVER_LOG=""
JWT_TOKEN=""
BLOB_ROOT=""
SQLITE_COPY=""
CONFIG_WRITER=""
CONFIG_EMPTY=""
RESULT_DIR=""
PNG_HEX=""
PNG_SIZE=""
THREEMF_HEX=""
THREEMF_SIZE=""

blob_result() {
    local code="$1"
    local detail="$2"
    if [[ "${code}" -ne 0 ]]; then
        EXIT_CODE=1
    fi
    print_result "${TEST_NUMBER}" "${TEST_COUNTER}" "${code}" "${detail}"
}

blob_http() {
    local method="$1"
    local url="$2"
    local outfile="$3"
    shift 3
    local status
    status=$(curl -sS -X "${method}" "$@" -o "${outfile}" -w '%{http_code}' \
        --connect-timeout 5 --max-time "${CURL_MAX_TIME}" "${url}" 2>/dev/null || true)
    printf '%s' "${status:-000}"
}

blob_sha256() {
    local line
    line=$(sha256sum "$1")
    printf '%s' "${line%% *}"
}

blob_file_size() {
    stat -c%s "$1"
}

blob_object_path() {
    local hex="$1"
    printf '%s/sha256/%s/%s/%s' "${BLOB_ROOT}" "${hex:0:2}" "${hex:2:2}" "${hex:4}"
}

blob_object_count() {
    local count
    if [[ ! -d "${BLOB_ROOT}/sha256" ]]; then
        printf '0'
        return 0
    fi
    count=$(find "${BLOB_ROOT}/sha256" -type f | wc -l)
    printf '%s' "${count//[[:space:]]/}"
}

blob_jwt_roles() {
    local token="$1"
    local payload pad mod json
    payload="${token#*.}"
    payload="${payload%%.*}"
    payload="${payload//-/+}"
    payload="${payload//_/\/}"
    mod=$(( ${#payload} % 4 ))
    pad="${payload}"
    if [[ "${mod}" -eq 2 ]]; then
        pad="${pad}=="
    elif [[ "${mod}" -eq 3 ]]; then
        pad="${pad}="
    elif [[ "${mod}" -eq 1 ]]; then
        printf ''
        return 0
    fi
    json=$(printf '%s' "${pad}" | base64 -d 2>/dev/null || true)
    printf '%s' "${json}" | jq -r '.roles // empty'
}

blob_role_listed() {
    local roles="$1"
    local want="$2"
    local rest item
    rest="${roles},"
    while [[ -n "${rest}" ]]; do
        item="${rest%%,*}"
        rest="${rest#*,}"
        if [[ "${item}" == "${want}" ]]; then
            return 0
        fi
    done
    return 1
}

blob_flip_last_byte() {
    local path="$1"
    local size offset byte new fmt
    size=$(stat -c%s "${path}")
    if [[ "${size}" -lt 1 ]]; then
        return 1
    fi
    offset=$(( size - 1 ))
    byte=$(od -An -tu1 -N 1 -j "${offset}" "${path}")
    byte="${byte//[[:space:]]/}"
    new=$(( (byte + 1) % 256 ))
    fmt=$(printf '\\%03o' "${new}")
    chmod u+w "${path}"
    printf '%b' "${fmt}" | dd of="${path}" bs=1 seek="${offset}" conv=notrunc status=none
}

blob_login() {
    local base_url="$1"
    local outfile="$2"
    local body status token
    body=$(jq -n \
        --arg login_id "${HYDROGEN_MAILADMIN_NAME}" \
        --arg password "${HYDROGEN_MAILADMIN_PASS}" \
        --arg api_key "${HYDROGEN_DEMO_API_KEY}" \
        '{database: "Acuranzo", login_id: $login_id, password: $password, api_key: $api_key, tz: "America/Vancouver"}')
    status=$(blob_http POST "${base_url}/api/auth/login" "${outfile}" \
        -H "Content-Type: application/json" \
        --data-binary "${body}")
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

blob_wait_ready() {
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

blob_stop_current() {
    local label="$1"
    if [[ -z "${HYDROGEN_PID}" ]]; then
        return 0
    fi
    print_subtest "${TEST_NUMBER}" "${TEST_COUNTER}" "Stop Hydrogen (${label})"
    # shellcheck disable=SC2310 # Score the shutdown, then clear the PID
    if stop_hydrogen "${HYDROGEN_PID}" "${SERVER_LOG}" "${SHUTDOWN_TIMEOUT}" "${SHUTDOWN_ACTIVITY_TIMEOUT}" "${DIAG_TEST_DIR}"; then
        blob_result 0 "Server stopped"
    else
        blob_result 1 "Server shutdown failed"
    fi
    HYDROGEN_PID=""
}

blob_put_file() {
    local store="$1"
    local hex="$2"
    local file="$3"
    local outfile="$4"
    local token="${5:-}"
    local -a headers
    headers=(-H "Authorization: Bearer ${JWT_TOKEN}" -H "Content-Type: application/octet-stream")
    if [[ -n "${token}" ]]; then
        headers+=(-H "Blob-Token: ${token}")
    fi
    blob_http PUT "http://127.0.0.1:${WEB_PORT}/api/blob/${store}/${hex}" "${outfile}" \
        "${headers[@]}" \
        --data-binary "@${file}"
}

blob_cleanup_files() {
    if [[ -n "${BLOB_ROOT}" && "${BLOB_ROOT}" == "${DIAG_TEST_DIR}/"* ]]; then
        rm -rf "${BLOB_ROOT}"
    fi
    if [[ -n "${SQLITE_COPY}" ]]; then
        rm -f "${SQLITE_COPY}" "${SQLITE_COPY}-wal" "${SQLITE_COPY}-shm"
    fi
    if [[ -n "${CONFIG_WRITER}" ]]; then
        rm -f "${CONFIG_WRITER}"
    fi
    if [[ -n "${CONFIG_EMPTY}" ]]; then
        rm -f "${CONFIG_EMPTY}"
    fi
}

print_subtest "${TEST_NUMBER}" "${TEST_COUNTER}" "Prerequisites"
if [[ -z "${PAYLOAD_KEY:-}" || -z "${HYDROGEN_DEMO_JWT_KEY:-}" || -z "${HYDROGEN_DEMO_API_KEY:-}" || -z "${HYDROGEN_MAILADMIN_NAME:-}" || -z "${HYDROGEN_MAILADMIN_PASS:-}" ]]; then
    blob_result 1 "Missing PAYLOAD_KEY, JWT, API key, or mailadmin credentials"
elif [[ ! -f "${BASELINE_SQLITE}" || ! -f "${PNG_FILE}" || ! -f "${THREEMF_FILE}" || ! -f "${CONFIG_TEMPLATE}" ]]; then
    blob_result 1 "Missing SQLite fixture, sample.png, 3DBenchy.3mf, or the config template"
else
    # shellcheck disable=SC2310 # Continue after a missing binary
    if find_hydrogen_binary "${PROJECT_DIR}"; then
        blob_result 0 "Binary ${HYDROGEN_BIN_BASE}"
    else
        blob_result 1 "Hydrogen binary not found"
    fi
fi

if [[ "${EXIT_CODE}" -eq 0 ]]; then
    print_subtest "${TEST_NUMBER}" "${TEST_COUNTER}" "Prepare archive, key, and SQLite copy"
    BLOB_ROOT="${DIAG_TEST_DIR}/blob-root"
    SQLITE_COPY="${DIAG_TEST_DIR}/hydrodemo_${TIMESTAMP}.sqlite"
    CONFIG_WRITER="${DIAG_TEST_DIR}/hydrogen_test_74_writer.json"
    CONFIG_EMPTY="${DIAG_TEST_DIR}/hydrogen_test_74_empty_roles.json"
    RESULT_DIR="${DIAG_TEST_DIR}/responses"
    key_raw=$(openssl rand -base64 32) || true
    key_raw="${key_raw//$'\n'/}"
    HYDROGEN_TEST_BLOB_KEY="${key_raw}"
    export HYDROGEN_TEST_BLOB_KEY
    PNG_HEX=$(blob_sha256 "${PNG_FILE}")
    PNG_SIZE=$(blob_file_size "${PNG_FILE}")
    THREEMF_HEX=$(blob_sha256 "${THREEMF_FILE}")
    THREEMF_SIZE=$(blob_file_size "${THREEMF_FILE}")
    copy_ok=0
    if mkdir -p "${BLOB_ROOT}" "${RESULT_DIR}" && chmod 2775 "${BLOB_ROOT}" && cp "${BASELINE_SQLITE}" "${SQLITE_COPY}"; then
        if [[ -f "${BASELINE_SQLITE}-wal" ]]; then
            cp "${BASELINE_SQLITE}-wal" "${SQLITE_COPY}-wal"
        fi
        if [[ -f "${BASELINE_SQLITE}-shm" ]]; then
            cp "${BASELINE_SQLITE}-shm" "${SQLITE_COPY}-shm"
        fi
        copy_ok=1
    fi
    if [[ "${copy_ok}" -eq 1 ]] && \
        jq --arg db "${SQLITE_COPY}" --arg root "${BLOB_ROOT}" \
            '.Databases.Connections[0].Database = $db | .Blobs.Stores |= map(.Root = $root)' \
            "${CONFIG_TEMPLATE}" > "${CONFIG_WRITER}" && \
        jq --arg db "${SQLITE_COPY}" --arg root "${BLOB_ROOT}" \
            '.Databases.Connections[0].Database = $db | .Blobs.Stores |= map(.Root = $root | .WriteRoles = "")' \
            "${CONFIG_TEMPLATE}" > "${CONFIG_EMPTY}" && \
        [[ -n "${HYDROGEN_TEST_BLOB_KEY}" && "${#PNG_HEX}" -eq 64 && "${#THREEMF_HEX}" -eq 64 ]]; then
        blob_result 0 "Root ${BLOB_ROOT}, png ${PNG_SIZE} bytes, 3mf ${THREEMF_SIZE} bytes"
    else
        blob_result 1 "Could not prepare the key, the archive, or the SQLite copy"
    fi
fi

if [[ "${EXIT_CODE}" -eq 0 ]]; then
    print_subtest "${TEST_NUMBER}" "${TEST_COUNTER}" "Start Hydrogen (writer)"
    SERVER_LOG="${LOGS_DIR}/test_${TEST_NUMBER}_${TIMESTAMP}_writer.log"
    temp_pid_var="HYDROGEN_PID_74_WRITER"
    # shellcheck disable=SC2310 # Score startup, then keep going to the shutdown
    if start_hydrogen_with_pid "${CONFIG_WRITER}" "${SERVER_LOG}" "${STARTUP_TIMEOUT}" "${HYDROGEN_BIN}" "${temp_pid_var}"; then
        HYDROGEN_PID=$(eval "echo \${${temp_pid_var}}")
        blob_result 0 "Server started PID ${HYDROGEN_PID}"
    else
        blob_result 1 "Server failed to start"
    fi
fi

if [[ "${EXIT_CODE}" -eq 0 ]]; then
    print_subtest "${TEST_NUMBER}" "${TEST_COUNTER}" "Wait for HTTP ready"
    # shellcheck disable=SC2310 # Score the readiness check
    if wait_for_server_ready "http://127.0.0.1:${WEB_PORT}"; then
        blob_result 0 "HTTP ready on ${WEB_PORT}"
    else
        blob_result 1 "HTTP not ready on ${WEB_PORT}"
    fi
fi

if [[ "${EXIT_CODE}" -eq 0 ]]; then
    print_subtest "${TEST_NUMBER}" "${TEST_COUNTER}" "Wait for READY FOR REQUESTS"
    # shellcheck disable=SC2310 # Score the log wait
    if blob_wait_ready "${SERVER_LOG}"; then
        blob_result 0 "Database ready"
    else
        blob_result 1 "READY FOR REQUESTS not seen"
    fi
fi

if [[ "${EXIT_CODE}" -eq 0 ]]; then
    print_subtest "${TEST_NUMBER}" "${TEST_COUNTER}" "Blob stores are open"
    if "${GREP}" -q 'Blobs store "mail" is open' "${SERVER_LOG}" && \
        "${GREP}" -q 'Blobs store "share" is open' "${SERVER_LOG}"; then
        blob_result 0 "mail and share are open on one root"
    else
        blob_result 1 "A blob store did not open"
    fi
fi

if [[ "${EXIT_CODE}" -eq 0 ]]; then
    print_subtest "${TEST_NUMBER}" "${TEST_COUNTER}" "Acquire mailadmin JWT"
    login_file="${RESULT_DIR}/login_writer.json"
    # shellcheck disable=SC2310 # A failed login is the subtest result
    if JWT_TOKEN=$(blob_login "http://127.0.0.1:${WEB_PORT}" "${login_file}"); then
        roles=$(blob_jwt_roles "${JWT_TOKEN}")
        # shellcheck disable=SC2310 # The role check is the assertion
        if blob_role_listed "${roles}" "1"; then
            blob_result 0 "JWT roles include 1"
        else
            print_message "${TEST_NUMBER}" "${TEST_COUNTER}" "roles=${roles}"
            blob_result 1 "JWT roles do not include 1"
        fi
    else
        blob_result 1 "mailadmin login failed"
    fi
fi

if [[ "${EXIT_CODE}" -eq 0 ]]; then
    print_subtest "${TEST_NUMBER}" "${TEST_COUNTER}" "Missing JWT is rejected"
    status=$(blob_http GET "http://127.0.0.1:${WEB_PORT}/api/blob/mail/${PNG_HEX}" "${RESULT_DIR}/no_jwt.bin")
    if [[ "${status}" == "401" ]]; then
        blob_result 0 "GET without a JWT returned 401"
    else
        blob_result 1 "GET without a JWT returned ${status}"
    fi
fi

if [[ "${EXIT_CODE}" -eq 0 ]]; then
    print_subtest "${TEST_NUMBER}" "${TEST_COUNTER}" "Small put of sample.png"
    status=$(blob_put_file "mail" "${PNG_HEX}" "${PNG_FILE}" "${RESULT_DIR}/put_png.json")
    created=$(jq -r '.created | tostring' "${RESULT_DIR}/put_png.json" 2>/dev/null || true)
    ctype=$(jq -r '.content_type // empty' "${RESULT_DIR}/put_png.json" 2>/dev/null || true)
    blen=$(jq -r '.byte_len // empty' "${RESULT_DIR}/put_png.json" 2>/dev/null || true)
    count=$(blob_object_count)
    if [[ "${status}" == "200" && "${created}" == "true" && "${ctype}" == "image/png" && "${blen}" == "${PNG_SIZE}" && "${count}" == "1" ]]; then
        blob_result 0 "created true, image/png, one file"
    else
        print_message "${TEST_NUMBER}" "${TEST_COUNTER}" "status=${status} created=${created} type=${ctype} len=${blen} files=${count}"
        blob_result 1 "Small put did not publish sample.png"
    fi
fi

if [[ "${EXIT_CODE}" -eq 0 ]]; then
    print_subtest "${TEST_NUMBER}" "${TEST_COUNTER}" "Second put keeps one file"
    status=$(blob_put_file "mail" "${PNG_HEX}" "${PNG_FILE}" "${RESULT_DIR}/put_png_again.json")
    created=$(jq -r '.created | tostring' "${RESULT_DIR}/put_png_again.json" 2>/dev/null || true)
    count=$(blob_object_count)
    if [[ "${status}" == "200" && "${created}" == "false" && "${count}" == "1" ]]; then
        blob_result 0 "created false and the directory still has one file"
    else
        print_message "${TEST_NUMBER}" "${TEST_COUNTER}" "status=${status} created=${created} files=${count}"
        blob_result 1 "Second put did not deduplicate"
    fi
fi

if [[ "${EXIT_CODE}" -eq 0 ]]; then
    print_subtest "${TEST_NUMBER}" "${TEST_COUNTER}" "Get returns the plaintext"
    status=$(blob_http GET "http://127.0.0.1:${WEB_PORT}/api/blob/mail/${PNG_HEX}" "${RESULT_DIR}/get_png.bin" \
        -H "Authorization: Bearer ${JWT_TOKEN}")
    # shellcheck disable=SC2310 # cmp is the assertion
    if [[ "${status}" == "200" ]] && cmp -s "${PNG_FILE}" "${RESULT_DIR}/get_png.bin"; then
        blob_result 0 "GET body matches sample.png"
    else
        blob_result 1 "GET returned ${status} and did not match sample.png"
    fi
fi

if [[ "${EXIT_CODE}" -eq 0 ]]; then
    print_subtest "${TEST_NUMBER}" "${TEST_COUNTER}" "Info returns one object"
    status=$(blob_http GET "http://127.0.0.1:${WEB_PORT}/api/blob/mail/${PNG_HEX}/info" "${RESULT_DIR}/info_png.json" \
        -H "Authorization: Bearer ${JWT_TOKEN}")
    # shellcheck disable=SC2310 # jq -e is the assertion
    if [[ "${status}" == "200" ]] && jq -e \
        --arg id "sha256:${PNG_HEX}" \
        --argjson n "${PNG_SIZE}" \
        'type == "object" and (keys | length) == 4 and .id == $id and .byte_len == $n and .content_type == "image/png" and (.created_at | type == "string") and (.created_at | length) > 0' \
        "${RESULT_DIR}/info_png.json" >/dev/null; then
        blob_result 0 "id, byte_len, content_type, created_at"
    else
        blob_result 1 "Info was not one object for sample.png"
    fi
fi

if [[ "${EXIT_CODE}" -eq 0 ]]; then
    print_subtest "${TEST_NUMBER}" "${TEST_COUNTER}" "Second store does not add a file"
    status=$(blob_put_file "share" "${PNG_HEX}" "${PNG_FILE}" "${RESULT_DIR}/put_share.json")
    created=$(jq -r '.created | tostring' "${RESULT_DIR}/put_share.json" 2>/dev/null || true)
    count=$(blob_object_count)
    if [[ "${status}" == "200" && "${created}" == "false" && "${count}" == "1" ]]; then
        blob_result 0 "share put of the same bytes left one file"
    else
        print_message "${TEST_NUMBER}" "${TEST_COUNTER}" "status=${status} created=${created} files=${count}"
        blob_result 1 "Second store added a file or did not return created false"
    fi
fi

if [[ "${EXIT_CODE}" -eq 0 ]]; then
    print_subtest "${TEST_NUMBER}" "${TEST_COUNTER}" "Probe, token, and 3MF put"
    probe_body=$(jq -n --arg hash "sha256:${THREEMF_HEX}" --argjson byte_len "${THREEMF_SIZE}" \
        '{hash: $hash, byte_len: $byte_len}')
    status=$(blob_http POST "http://127.0.0.1:${WEB_PORT}/api/blob/mail/probe" "${RESULT_DIR}/probe_3mf.json" \
        -H "Authorization: Bearer ${JWT_TOKEN}" \
        -H "Content-Type: application/json" \
        --data-binary "${probe_body}")
    token=$(jq -r '.token // empty' "${RESULT_DIR}/probe_3mf.json" 2>/dev/null || true)
    if [[ "${status}" != "404" || -z "${token}" ]]; then
        print_message "${TEST_NUMBER}" "${TEST_COUNTER}" "probe status=${status}"
        blob_result 1 "Probe of 3DBenchy.3mf did not return a token"
    else
        status=$(blob_put_file "mail" "${THREEMF_HEX}" "${THREEMF_FILE}" "${RESULT_DIR}/put_3mf.json" "${token}")
        created=$(jq -r '.created | tostring' "${RESULT_DIR}/put_3mf.json" 2>/dev/null || true)
        ctype=$(jq -r '.content_type // empty' "${RESULT_DIR}/put_3mf.json" 2>/dev/null || true)
        count=$(blob_object_count)
        get_status=$(blob_http GET "http://127.0.0.1:${WEB_PORT}/api/blob/mail/${THREEMF_HEX}" "${RESULT_DIR}/get_3mf.bin" \
            -H "Authorization: Bearer ${JWT_TOKEN}")
        # shellcheck disable=SC2310 # cmp is the assertion
        if [[ "${status}" == "200" && "${created}" == "true" && "${ctype}" == "application/zip" && "${count}" == "2" && "${get_status}" == "200" ]] && \
            cmp -s "${THREEMF_FILE}" "${RESULT_DIR}/get_3mf.bin"; then
            blob_result 0 "3MF stored with a probe token and read back"
        else
            print_message "${TEST_NUMBER}" "${TEST_COUNTER}" "put=${status} created=${created} type=${ctype} files=${count} get=${get_status}"
            blob_result 1 "Probe put of 3DBenchy.3mf failed"
        fi
    fi
fi

if [[ "${EXIT_CODE}" -eq 0 ]]; then
    print_subtest "${TEST_NUMBER}" "${TEST_COUNTER}" "Tampered ciphertext is not returned"
    png_path=$(blob_object_path "${PNG_HEX}")
    # shellcheck disable=SC2310 # The flip is setup for the GET
    if blob_flip_last_byte "${png_path}"; then
        status=$(blob_http GET "http://127.0.0.1:${WEB_PORT}/api/blob/mail/${PNG_HEX}" "${RESULT_DIR}/get_tampered.bin" \
            -H "Authorization: Bearer ${JWT_TOKEN}")
        # shellcheck disable=SC2310 # cmp tells us the plaintext was not returned
        if [[ "${status}" == "500" ]] && ! cmp -s "${PNG_FILE}" "${RESULT_DIR}/get_tampered.bin"; then
            blob_result 0 "GET of the tampered file returned 500"
        else
            blob_result 1 "Tampered GET returned ${status}"
        fi
    else
        blob_result 1 "Could not flip a byte in the ciphertext"
    fi
fi

if [[ "${EXIT_CODE}" -eq 0 ]]; then
    print_subtest "${TEST_NUMBER}" "${TEST_COUNTER}" "Reconcile reports the deleted ciphertext"
    png_path=$(blob_object_path "${PNG_HEX}")
    rm -f "${png_path}"
    status=$(blob_http POST "http://127.0.0.1:${WEB_PORT}/api/blob/mail/reconcile" "${RESULT_DIR}/reconcile.json" \
        -H "Authorization: Bearer ${JWT_TOKEN}")
    missing=$(jq -r --arg id "sha256:${PNG_HEX}" --argjson n "${PNG_SIZE}" \
        'if type == "array" then [.[] | select(.id == $id and .problem == "missing" and .byte_len == $n)] | length else -1 end' \
        "${RESULT_DIR}/reconcile.json" 2>/dev/null || true)
    other=$(jq -r --arg id "sha256:${THREEMF_HEX}" \
        'if type == "array" then [.[] | select(.id == $id)] | length else -1 end' \
        "${RESULT_DIR}/reconcile.json" 2>/dev/null || true)
    total=$(jq -r 'if type == "array" then length else -1 end' "${RESULT_DIR}/reconcile.json" 2>/dev/null || true)
    count=$(blob_object_count)
    if [[ "${status}" == "200" && "${missing}" == "1" && "${other}" == "0" && "${total}" == "1" && "${count}" == "1" ]]; then
        blob_result 0 "Reconcile reported the missing PNG and left the 3MF"
    else
        print_message "${TEST_NUMBER}" "${TEST_COUNTER}" "status=${status} missing=${missing} other=${other} total=${total} files=${count}"
        blob_result 1 "Reconcile did not report only the deleted ciphertext"
    fi
fi

if [[ "${EXIT_CODE}" -eq 0 ]]; then
    blob_coverage_exercise
fi

blob_stop_current "writer"

if [[ "${EXIT_CODE}" -eq 0 ]]; then
    print_subtest "${TEST_NUMBER}" "${TEST_COUNTER}" "Start Hydrogen (empty WriteRoles)"
    SERVER_LOG="${LOGS_DIR}/test_${TEST_NUMBER}_${TIMESTAMP}_empty.log"
    temp_pid_var="HYDROGEN_PID_74_EMPTY"
    # shellcheck disable=SC2310 # Score startup, then keep going to the shutdown
    if start_hydrogen_with_pid "${CONFIG_EMPTY}" "${SERVER_LOG}" "${STARTUP_TIMEOUT}" "${HYDROGEN_BIN}" "${temp_pid_var}"; then
        HYDROGEN_PID=$(eval "echo \${${temp_pid_var}}")
        blob_result 0 "Server started PID ${HYDROGEN_PID}"
    else
        blob_result 1 "Empty-roles server failed to start"
    fi
fi

if [[ "${EXIT_CODE}" -eq 0 ]]; then
    print_subtest "${TEST_NUMBER}" "${TEST_COUNTER}" "Wait for empty-roles server"
    # shellcheck disable=SC2310 # Both waits are the assertion
    if wait_for_server_ready "http://127.0.0.1:${WEB_PORT}" && blob_wait_ready "${SERVER_LOG}"; then
        blob_result 0 "Empty-roles server is ready"
    else
        blob_result 1 "Empty-roles server was not ready"
    fi
fi

if [[ "${EXIT_CODE}" -eq 0 ]]; then
    print_subtest "${TEST_NUMBER}" "${TEST_COUNTER}" "Empty WriteRoles refuses put"
    login_file="${RESULT_DIR}/login_empty.json"
    # shellcheck disable=SC2310 # Login failure is the subtest result
    if JWT_TOKEN=$(blob_login "http://127.0.0.1:${WEB_PORT}" "${login_file}"); then
        before=$(blob_object_count)
        status=$(blob_put_file "mail" "${PNG_HEX}" "${PNG_FILE}" "${RESULT_DIR}/put_forbidden.json")
        after=$(blob_object_count)
        if [[ "${status}" == "403" && "${before}" == "${after}" ]]; then
            blob_result 0 "PUT returned 403 and the file count stayed ${after}"
        else
            print_message "${TEST_NUMBER}" "${TEST_COUNTER}" "status=${status} before=${before} after=${after}"
            blob_result 1 "Empty WriteRoles did not refuse the put"
        fi
    else
        blob_result 1 "mailadmin login failed on the empty-roles server"
    fi
fi

blob_stop_current "empty WriteRoles"
blob_cleanup_files

print_test_completion "${TEST_NAME}" "${TEST_ABBR}" "${TEST_NUMBER}" "${TEST_VERSION}"

# Return status code if sourced, exit if run standalone
${ORCHESTRATION:-false} && return "${EXIT_CODE}" || exit "${EXIT_CODE}"
