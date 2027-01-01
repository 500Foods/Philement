#!/usr/bin/env bash

# shellcheck disable=SC2154 # globals come from test_42 and framework.sh
# shellcheck disable=SC2034 # EXIT_CODE and PASS_COUNT are owned by the test script
# shellcheck disable=SC2312 # command output is checked on the next line

# Back-channel logout and account-proxy cases for tests/test_42_oidc_rp.sh.
#
# One SQLite server on port 5253. The database is a private copy of
# hydrodemo.sqlite with AutoMigration on, so QueryRef #207 and #208
# load from the payload. The shared demo file is not migrated.
# BackchannelLogout stays off on every checked-in Test 42 config.
#
# Account proxy is a second server on port 5254. It logs in through the
# existing callback, then calls one allowlisted mock path. Checked-in
# Test 42 configs still leave IdpTokens.Store and AccountProxy off.
# After that login the same server expires the stored access token and
# calls the proxy again. The mock refresh grant supplies the new token.

# CHANGELOG
# 1.2.0 - 2026-12-31 - Expired access token refreshes, and invalid_grant is 409
# 1.1.0 - 2026-12-31 - Account proxy on port 5254 and H.idp.request
# 1.0.0 - 2026-12-31 - Bad body, one valid logout token, and replayed jti

[[ -n "${OIDC_RP_BACKCHANNEL_GUARD:-}" ]] && return 0
OIDC_RP_BACKCHANNEL_GUARD="true"

OIDC_BC_NAME="OIDC Back-channel Logout"
OIDC_BC_VERSION="1.2.0"
OIDC_BC_PORT=5253
OIDC_BC_PATH="/api/auth/oidc/backchannel-logout"
OIDC_AP_NAME="OIDC Account Proxy"
OIDC_AP_PORT=5254
OIDC_AP_PATH="/realms/test/_test/account"
OIDC_AP_KEY="0000000000000000000000000000000000000000000000000000000000000000"
OIDC_AP_DB=""

oidc_bc_result() {
    local ok="$1"
    local message="$2"
    if [[ "${ok}" -eq 0 ]]; then
        print_result "${TEST_NUMBER}" "${TEST_COUNTER}" 0 "${message}"
        PASS_COUNT=$(( PASS_COUNT + 1 ))
    else
        print_result "${TEST_NUMBER}" "${TEST_COUNTER}" 1 "${message}"
        EXIT_CODE=1
    fi
}

oidc_bc_note() {
    local file="$1"
    local line
    line=$(jq -c '{error, error_description}' "${file}" 2>/dev/null || true)
    if [[ -z "${line}" || "${line}" == "null" ]]; then
        line=$(head -c 300 "${file}" 2>/dev/null || true)
    fi
    if [[ -n "${line}" ]]; then
        print_message "${TEST_NUMBER}" "${TEST_COUNTER}" "${line}"
    fi
}

oidc_bc_post() {
    local url="$1"
    local token="$2"
    local body_file="$3"
    local hdr_file="$4"
    local status
    status=$(curl -s -D "${hdr_file}" -o "${body_file}" -w "%{http_code}" \
        -H "Content-Type: application/x-www-form-urlencoded" \
        --data-urlencode "logout_token=${token}" \
        --connect-timeout 10 --max-time 30 \
        "${url}" 2>/dev/null || true)
    if [[ -z "${status}" ]]; then
        status="000"
    fi
    printf '%s' "${status}"
}

oidc_bc_wait_ready() {
    local log="$1"
    local timeout="$2"
    local deadline
    deadline=$(( $(date +%s) + timeout ))
    while [[ "$(date +%s)" -lt "${deadline}" ]]; do
        # shellcheck disable=SC2310 # not ready yet is the poll, not a failure
        if "${GREP}" -q "READY FOR REQUESTS" "${log}" 2>/dev/null; then
            return 0
        fi
        sleep 0.2
    done
    return 1
}

oidc_bc_prepare() {
    local src="${PROJECT_DIR}/tests/artifacts/database/sqlite/hydrodemo.sqlite"
    local dest="${DIAG_TEST_DIR}/hydrodemo_backchannel.sqlite"
    local config="${DIAG_TEST_DIR}/hydrogen_test_42_backchannel.json"
    local issuer="http://localhost:${MOCK_KC_PORT}/realms/test"
    local prepared=1

    print_subtest "${TEST_NUMBER}" "${TEST_COUNTER}" "Prepare back-channel logout database"
    if [[ ! -f "${src}" ]]; then
        oidc_bc_result 1 "Demo SQLite database is missing"
        return 1
    fi
    if [[ ! -f "${CONFIG_PATH_FULL}" ]]; then
        oidc_bc_result 1 "Full OIDC config is missing"
        return 1
    fi
    # shellcheck disable=SC2310 # a failed backup is the prepare result
    if ! LC_ALL=C.UTF-8 sqlite3 "${src}" ".backup '${dest}'" \
        2>"${DIAG_TEST_DIR}/backchannel_backup.err"; then
        prepared=0
        oidc_bc_note "${DIAG_TEST_DIR}/backchannel_backup.err"
    fi
    if [[ "${prepared}" -eq 1 ]]; then
        # shellcheck disable=SC2310 # a failed config write is the prepare result
        if ! jq \
            --arg db "${dest}" \
            --arg issuer "${issuer}" \
            --argjson port "${OIDC_BC_PORT}" \
            '.Server.ServerName = "hydrogen-test-42-oidc-rp-backchannel"
            | .WebServer.Port = $port
            | .Databases.Connections[0].Database = $db
            | .Databases.Connections[0].AutoMigration = true
            | .OIDC_RP.Providers[0].Issuer = $issuer
            | .OIDC_RP.Providers[0].RedirectUri = ("http://localhost:" + ($port | tostring) + "/api/auth/oidc/callback")
            | .OIDC_RP.Providers[0].BackchannelLogout = {"Enabled": true}' \
            "${CONFIG_PATH_FULL}" > "${config}" \
            2>"${DIAG_TEST_DIR}/backchannel_config.err"; then
            prepared=0
            oidc_bc_note "${DIAG_TEST_DIR}/backchannel_config.err"
        fi
    fi
    if [[ "${prepared}" -eq 1 && -s "${config}" ]]; then
        OIDC_BC_CONFIG="${config}"
        print_message "${TEST_NUMBER}" "${TEST_COUNTER}" "Private database ${dest}"
        oidc_bc_result 0 "AutoMigration copy on port ${OIDC_BC_PORT}"
        return 0
    fi
    oidc_bc_result 1 "Could not copy the database or write the config"
    return 1
}

oidc_bc_bad_body() {
    local url="$1"
    local body_file="${DIAG_TEST_DIR}/backchannel_bad.json"
    local hdr_file="${DIAG_TEST_DIR}/backchannel_bad.hdr"
    local status
    local error

    print_subtest "${TEST_NUMBER}" "${TEST_COUNTER}" "Back-channel body that is not a logout token"
    status=$(oidc_bc_post "${url}" "not-a-logout-token" "${body_file}" "${hdr_file}")
    error=$(jq -r '.error // empty' "${body_file}" 2>/dev/null || true)
    if [[ "${status}" == "400" && "${error}" == "invalid_request" ]]; then
        oidc_bc_result 0 "HTTP 400 invalid_request"
        return 0
    fi
    print_message "${TEST_NUMBER}" "${TEST_COUNTER}" "HTTP ${status}"
    oidc_bc_note "${body_file}"
    oidc_bc_result 1 "Expected HTTP 400 invalid_request"
    return 1
}

oidc_bc_mint() {
    local out="$1"
    local response="${DIAG_TEST_DIR}/backchannel_mint.json"
    local status
    local token
    status=$(curl -s -o "${response}" -w "%{http_code}" -X POST \
        --connect-timeout 10 --max-time 30 \
        "http://localhost:${MOCK_KC_PORT}/realms/test/_test/logout-token" \
        2>/dev/null || true)
    if [[ -z "${status}" ]]; then
        status="000"
    fi
    token=$(jq -r '.logout_token // empty' "${response}" 2>/dev/null || true)
    if [[ "${status}" == "200" && -n "${token}" && "${token}" == *.*.* ]]; then
        printf '%s\n' "${token}" > "${out}"
        return 0
    fi
    print_message "${TEST_NUMBER}" "${TEST_COUNTER}" "Mock logout-token HTTP ${status}"
    oidc_bc_note "${response}"
    return 1
}

oidc_bc_valid() {
    local url="$1"
    local token_file="$2"
    local body_file="${DIAG_TEST_DIR}/backchannel_ok.body"
    local hdr_file="${DIAG_TEST_DIR}/backchannel_ok.hdr"
    local token
    local status

    print_subtest "${TEST_NUMBER}" "${TEST_COUNTER}" "Back-channel valid logout token"
    # shellcheck disable=SC2310 # mint failure is this subtest's result
    if ! oidc_bc_mint "${token_file}"; then
        oidc_bc_result 1 "Mock did not sign a logout token"
        return 1
    fi
    token=""
    IFS= read -r token < "${token_file}" || true
    status=$(oidc_bc_post "${url}" "${token}" "${body_file}" "${hdr_file}")
    if [[ "${status}" == "503" ]]; then
        oidc_bc_note "${body_file}"
        oidc_bc_result 1 "HTTP 503 temporarily_unavailable. Stop before regenerating the payload."
        return 1
    fi
    # shellcheck disable=SC2310 # header check is the assertion
    if [[ "${status}" == "200" && ! -s "${body_file}" ]] \
        && "${GREP}" -iq '^cache-control:[[:space:]]*no-store' "${hdr_file}"; then
        oidc_bc_result 0 "HTTP 200 empty body, Cache-Control no-store"
        return 0
    fi
    print_message "${TEST_NUMBER}" "${TEST_COUNTER}" "HTTP ${status}"
    oidc_bc_note "${body_file}"
    oidc_bc_result 1 "Expected HTTP 200, an empty body, and Cache-Control no-store"
    return 1
}

oidc_bc_replay() {
    local url="$1"
    local token_file="$2"
    local body_file="${DIAG_TEST_DIR}/backchannel_replay.json"
    local hdr_file="${DIAG_TEST_DIR}/backchannel_replay.hdr"
    local token
    local status
    local error
    local description

    print_subtest "${TEST_NUMBER}" "${TEST_COUNTER}" "Back-channel replayed logout token"
    token=""
    IFS= read -r token < "${token_file}" || true
    status=$(oidc_bc_post "${url}" "${token}" "${body_file}" "${hdr_file}")
    error=$(jq -r '.error // empty' "${body_file}" 2>/dev/null || true)
    description=$(jq -r '.error_description // empty' "${body_file}" 2>/dev/null || true)
    if [[ "${status}" == "400" && "${error}" == "invalid_request" && "${description}" == "replayed_jti" ]]; then
        oidc_bc_result 0 "HTTP 400 error_description replayed_jti"
        return 0
    fi
    print_message "${TEST_NUMBER}" "${TEST_COUNTER}" "HTTP ${status} error=${error} error_description=${description}"
    oidc_bc_note "${body_file}"
    oidc_bc_result 1 "Expected HTTP 400 invalid_request with error_description replayed_jti"
    return 1
}

oidc_ap_hits() {
    local file="${DIAG_TEST_DIR}/account_proxy_hits.json"
    local status
    local hits
    status=$(curl -s -o "${file}" -w "%{http_code}" \
        --connect-timeout 5 --max-time 10 \
        "http://localhost:${MOCK_KC_PORT}/realms/test/_test/account-hits" \
        2>/dev/null || true)
    if [[ -z "${status}" ]]; then
        status="000"
    fi
    hits=$(jq -r '.hits | tostring' "${file}" 2>/dev/null || true)
    if [[ "${status}" == "200" && "${hits}" =~ ^[0-9]+$ ]]; then
        printf '%s' "${hits}"
        return 0
    fi
    return 1
}

oidc_ap_write_lua() {
    local lua="${DIAG_TEST_DIR}/idp_exercise.lua"
    cat > "${lua}" <<'LUA'
local method = "GET"
local path = ""
if type(params) == "table" then
    if type(params.method) == "string" then
        method = params.method
    end
    if type(params.path) == "string" then
        path = params.path
    end
end
local result, err = H.idp.request(method, path)
local out = { ok = false }
if type(result) == "table" then
    out.ok = true
    out.status = result.status
    if type(result.body) == "string" then
        out.body = result.body
    end
    if type(result.json) == "table" then
        out.account = result.json.account
        out.forwarded = result.json.forwarded
    end
else
    out.code = "error"
    if type(err) == "table" and type(err.code) == "string" then
        out.code = err.code
    end
end
if type(H) == "table" and type(H.set_result_json) == "function" then
    H.set_result_json(out)
end
return 0
LUA
    if [[ -s "${lua}" ]]; then
        printf '%s' "${lua}"
        return 0
    fi
    return 1
}

oidc_ap_seed_script() {
    local db="$1"
    local lua="$2"
    local sql
    local out
    if [[ "${lua}" == *"'"* ]]; then
        printf 'lua path is not safe to quote'
        return 1
    fi
    sql=$(cat <<SQL
PRAGMA busy_timeout=8000;
CREATE TEMP TABLE idp_seed AS
    SELECT * FROM scripts WHERE group_name = 'Api' AND script_name = 'Echo';
UPDATE idp_seed
   SET group_name = 'Idp',
       script_name = 'Exercise',
       invokable = 1,
       options = '{}',
       summary = 'Test 42 account proxy exercise',
       code = readfile('${lua}');
INSERT INTO scripts SELECT * FROM idp_seed;
SELECT COUNT(*) FROM scripts WHERE group_name = 'Idp' AND script_name = 'Exercise';
SQL
)
    out=$(LC_ALL=C.UTF-8 sqlite3 "${db}" "${sql}" 2>&1 || true)
    out="${out##*$'\n'}"
    out="${out//$'\r'/}"
    out="${out//[[:space:]]/}"
    printf '%s' "${out}"
}

oidc_ap_prepare() {
    local src="${PROJECT_DIR}/tests/artifacts/database/sqlite/hydrodemo.sqlite"
    local dest="${DIAG_TEST_DIR}/hydrodemo_account_proxy.sqlite"
    OIDC_AP_DB="${dest}"
    local config="${DIAG_TEST_DIR}/hydrogen_test_42_account_proxy.json"
    local issuer="http://localhost:${MOCK_KC_PORT}/realms/test"
    local lua=""
    local seeded=""
    local prepared=1

    print_subtest "${TEST_NUMBER}" "${TEST_COUNTER}" "Prepare account proxy database"
    if [[ ! -f "${src}" ]]; then
        oidc_bc_result 1 "Demo SQLite database is missing"
        return 1
    fi
    if [[ ! -f "${CONFIG_PATH_FULL}" ]]; then
        oidc_bc_result 1 "Full OIDC config is missing"
        return 1
    fi
    # shellcheck disable=SC2310 # a failed backup is the prepare result
    if ! LC_ALL=C.UTF-8 sqlite3 "${src}" ".backup '${dest}'" \
        2>"${DIAG_TEST_DIR}/account_proxy_backup.err"; then
        prepared=0
        oidc_bc_note "${DIAG_TEST_DIR}/account_proxy_backup.err"
    fi
    if [[ "${prepared}" -eq 1 ]]; then
        lua=$(oidc_ap_write_lua || true)
        if [[ -z "${lua}" ]]; then
            prepared=0
        else
            seeded=$(oidc_ap_seed_script "${dest}" "${lua}")
            if [[ "${seeded}" != "1" ]]; then
                prepared=0
                print_message "${TEST_NUMBER}" "${TEST_COUNTER}" "Script seed: ${seeded}"
            fi
        fi
    fi
    if [[ "${prepared}" -eq 1 ]]; then
        # shellcheck disable=SC2310 # identity seed failure is the prepare result
        if ! seed_oidc_identity "${dest}" 1 "${issuer}" "mock-sub-12345"; then
            prepared=0
            print_message "${TEST_NUMBER}" "${TEST_COUNTER}" "Identity seed failed"
        fi
    fi
    if [[ "${prepared}" -eq 1 ]]; then
        # shellcheck disable=SC2310 # a failed config write is the prepare result
        if ! jq \
            --arg db "${dest}" \
            --arg issuer "${issuer}" \
            --arg key "${OIDC_AP_KEY}" \
            --arg allow "${OIDC_AP_PATH}" \
            --argjson port "${OIDC_AP_PORT}" \
            '.Server.ServerName = "hydrogen-test-42-oidc-rp-account"
            | .WebServer.Port = $port
            | .Databases.Connections[0].Database = $db
            | .Databases.Connections[0].AutoMigration = true
            | .OIDC_RP.Providers[0].Issuer = $issuer
            | .OIDC_RP.Providers[0].RedirectUri = ("http://localhost:" + ($port | tostring) + "/api/auth/oidc/callback")
            | .OIDC_RP.Providers[0].IdpTokens = {"Store": true, "EncryptionKey": $key}
            | .OIDC_RP.Providers[0].AccountProxy = {
                "Enabled": true,
                "Path": "/api/auth/oidc/account",
                "AllowedPaths": [{"Method": "GET", "Path": $allow}]
              }
            | .Scripting = {
                "Enabled": true,
                "WorkerCount": 2,
                "Orchestrator": "Orchestrators.Orchestrator",
                "DefaultDatabase": "Acuranzo",
                "DefaultQueryTimeout": 30,
                "DefaultMaxRuntime": 3600,
                "InstructionHookInterval": 5000,
                "MemorySoftLimitKB": 32768,
                "MemoryHardLimitKB": 65536,
                "Sandbox": {
                    "AllowOsTime": true,
                    "AllowOsExecute": false,
                    "AllowIo": false,
                    "AllowDebug": false,
                    "AllowLoadlib": false
                },
                "AllowDBModuleLoad": true
              }' \
            "${CONFIG_PATH_FULL}" > "${config}" \
            2>"${DIAG_TEST_DIR}/account_proxy_config.err"; then
            prepared=0
            oidc_bc_note "${DIAG_TEST_DIR}/account_proxy_config.err"
        fi
    fi
    if [[ "${prepared}" -eq 1 && -s "${config}" ]]; then
        OIDC_AP_CONFIG="${config}"
        print_message "${TEST_NUMBER}" "${TEST_COUNTER}" "Private database ${dest}"
        oidc_bc_result 0 "AutoMigration copy on port ${OIDC_AP_PORT}"
        return 0
    fi
    oidc_bc_result 1 "Could not copy the database, seed the script, or write the config"
    return 1
}

oidc_ap_post() {
    local body="$1"
    local body_file="$2"
    local hdr_file="$3"
    local status
    status=$(curl -s -D "${hdr_file}" -o "${body_file}" -w "%{http_code}" \
        -H "Authorization: Bearer ${OIDC_RP_LAST_JWT}" \
        -H "Content-Type: application/json" \
        --data-binary "${body}" \
        --connect-timeout 10 --max-time 30 \
        "http://localhost:${OIDC_AP_PORT}/api/auth/oidc/account" \
        2>/dev/null || true)
    if [[ -z "${status}" ]]; then
        status="000"
    fi
    printf '%s' "${status}"
}

oidc_ap_allowed() {
    local before="$1"
    local body_file="${DIAG_TEST_DIR}/account_proxy_ok.json"
    local hdr_file="${DIAG_TEST_DIR}/account_proxy_ok.hdr"
    local body
    local status
    local account
    local forwarded
    local after=""

    print_subtest "${TEST_NUMBER}" "${TEST_COUNTER}" "Account proxy allowed path"
    body=$(jq -n --arg path "${OIDC_AP_PATH}" '{method:"GET", path:$path}')
    status=$(oidc_ap_post "${body}" "${body_file}" "${hdr_file}")
    account=$(jq -r '.account // empty' "${body_file}" 2>/dev/null || true)
    forwarded=$(jq -r '.forwarded | tostring' "${body_file}" 2>/dev/null || true)
    after=$(oidc_ap_hits || true)
    # shellcheck disable=SC2310 # header check is the assertion
    if [[ "${status}" == "200" && "${account}" == "ok" && "${forwarded}" == "true" \
        && "${after}" == "$(( before + 1 ))" ]] \
        && "${GREP}" -iq '^cache-control:[[:space:]]*no-store' "${hdr_file}"; then
        OIDC_AP_HITS="${after}"
        oidc_bc_result 0 "HTTP 200 account ok, one upstream hit, Cache-Control no-store"
        return 0
    fi
    print_message "${TEST_NUMBER}" "${TEST_COUNTER}" "HTTP ${status} hits ${before}->${after}"
    oidc_bc_note "${body_file}"
    if [[ "${status}" == "404" ]]; then
        print_message "${TEST_NUMBER}" "${TEST_COUNTER}" \
            "HTTP 404 not_found. Check the server log for QueryRef 198 before regenerating the payload."
    fi
    oidc_bc_result 1 "Expected HTTP 200 with the upstream account body"
    return 1
}

oidc_ap_rejected() {
    local before="$1"
    local outside_file="${DIAG_TEST_DIR}/account_proxy_outside.json"
    local outside_hdr="${DIAG_TEST_DIR}/account_proxy_outside.hdr"
    local dot_file="${DIAG_TEST_DIR}/account_proxy_dot.json"
    local dot_hdr="${DIAG_TEST_DIR}/account_proxy_dot.hdr"
    local outside_body
    local dot_body
    local outside_status
    local dot_status
    local outside_error
    local dot_error
    local after=""

    print_subtest "${TEST_NUMBER}" "${TEST_COUNTER}" "Account proxy rejects a path that is not allowed"
    outside_body=$(jq -n '{method:"GET", path:"/realms/test/_test/other"}')
    outside_status=$(oidc_ap_post "${outside_body}" "${outside_file}" "${outside_hdr}")
    outside_error=$(jq -r '.error // empty' "${outside_file}" 2>/dev/null || true)
    dot_body=$(jq -n '{method:"GET", path:"/realms/test/../_test/account"}')
    dot_status=$(oidc_ap_post "${dot_body}" "${dot_file}" "${dot_hdr}")
    dot_error=$(jq -r '.error // empty' "${dot_file}" 2>/dev/null || true)
    after=$(oidc_ap_hits || true)
    if [[ "${outside_status}" == "403" && "${outside_error}" == "path_not_allowed" \
        && "${dot_status}" == "403" && "${dot_error}" == "path_not_allowed" \
        && "${after}" == "${before}" ]]; then
        oidc_bc_result 0 "HTTP 403 path_not_allowed, upstream hit count unchanged"
        return 0
    fi
    print_message "${TEST_NUMBER}" "${TEST_COUNTER}" \
        "outside HTTP ${outside_status} ${outside_error}; dotdot HTTP ${dot_status} ${dot_error}; hits ${before}->${after}"
    oidc_bc_note "${outside_file}"
    oidc_bc_note "${dot_file}"
    oidc_bc_result 1 "Expected HTTP 403 path_not_allowed and no upstream call"
    return 1
}

oidc_ap_script() {
    local before="$1"
    local body_file="${DIAG_TEST_DIR}/account_proxy_script.json"
    local body
    local status
    local job
    local ok
    local account
    local forwarded
    local upstream
    local after=""

    print_subtest "${TEST_NUMBER}" "${TEST_COUNTER}" "H.idp.request through Idp.Exercise"
    body=$(jq -n --arg path "${OIDC_AP_PATH}" \
        '{script:"Idp.Exercise", wait:true, timeout_seconds:15,
          params:{method:"GET", path:$path}}')
    status=$(curl -s -o "${body_file}" -w "%{http_code}" \
        -H "Authorization: Bearer ${OIDC_RP_LAST_JWT}" \
        -H "Content-Type: application/json" \
        --data-binary "${body}" \
        --connect-timeout 10 --max-time 30 \
        "http://localhost:${OIDC_AP_PORT}/api/conduit/script" \
        2>/dev/null || true)
    if [[ -z "${status}" ]]; then
        status="000"
    fi
    job=$(jq -r '.status // empty' "${body_file}" 2>/dev/null || true)
    ok=$(jq -r '.result.ok | tostring' "${body_file}" 2>/dev/null || true)
    account=$(jq -r '.result.account // empty' "${body_file}" 2>/dev/null || true)
    forwarded=$(jq -r '.result.forwarded | tostring' "${body_file}" 2>/dev/null || true)
    upstream=$(jq -r '.result.status | tostring' "${body_file}" 2>/dev/null || true)
    after=$(oidc_ap_hits || true)
    if [[ "${status}" == "200" && "${job}" == "completed" && "${ok}" == "true" \
        && "${account}" == "ok" && "${forwarded}" == "true" && "${upstream}" == "200" \
        && "${after}" == "$(( before + 1 ))" ]]; then
        oidc_bc_result 0 "Idp.Exercise returned the upstream account body"
        return 0
    fi
    print_message "${TEST_NUMBER}" "${TEST_COUNTER}" \
        "HTTP ${status} job=${job} ok=${ok} account=${account} forwarded=${forwarded} status=${upstream} hits ${before}->${after}"
    oidc_bc_note "${body_file}"
    oidc_bc_result 1 "Expected Idp.Exercise to return the same upstream result"
    return 1
}

oidc_ap_refresh_hits() {
    local file="${DIAG_TEST_DIR}/account_proxy_refresh_hits.json"
    local status
    local hits
    status=$(curl -s -o "${file}" -w "%{http_code}" \
        --connect-timeout 5 --max-time 10 \
        "http://localhost:${MOCK_KC_PORT}/realms/test/_test/account-hits" \
        2>/dev/null || true)
    if [[ -z "${status}" ]]; then
        status="000"
    fi
    hits=$(jq -r '.refresh_hits | tostring' "${file}" 2>/dev/null || true)
    if [[ "${status}" == "200" && "${hits}" =~ ^[0-9]+$ ]]; then
        printf '%s' "${hits}"
        return 0
    fi
    return 1
}

# Move every stored access expiry into the past. refresh_exp_unix stays
# in the future, so the sweep keeps the row and the next proxy call
# refreshes. PRAGMA busy_timeout prints first. The last line is changes().
oidc_ap_expire() {
    local sql
    local out
    sql=$(cat <<'SQL'
PRAGMA busy_timeout=8000;
UPDATE oidc_rp_idp_tokens
   SET access_exp_unix = 1
 WHERE refresh_exp_unix > 0;
SELECT changes();
SQL
)
    out=$(LC_ALL=C.UTF-8 sqlite3 "${OIDC_AP_DB}" "${sql}" 2>&1 || true)
    out="${out##*$'\n'}"
    out="${out//$'\r'/}"
    out="${out//[[:space:]]/}"
    printf '%s' "${out}"
}

oidc_ap_unknown_refresh() {
    local body_file="${DIAG_TEST_DIR}/account_proxy_unknown_refresh.json"
    local status
    local error

    print_subtest "${TEST_NUMBER}" "${TEST_COUNTER}" \
        "Mock rejects a refresh token it did not issue"
    mock_keycloak_reset_mode
    status=$(curl -s -o "${body_file}" -w "%{http_code}" \
        -H "Content-Type: application/x-www-form-urlencoded" \
        --data "grant_type=refresh_token&refresh_token=not-issued-by-mock" \
        --connect-timeout 5 --max-time 10 \
        "http://localhost:${MOCK_KC_PORT}/realms/test/protocol/openid-connect/token" \
        2>/dev/null || true)
    if [[ -z "${status}" ]]; then
        status="000"
    fi
    error=$(jq -r '.error // empty' "${body_file}" 2>/dev/null || true)
    if [[ "${status}" == "400" && "${error}" == "invalid_grant" ]]; then
        oidc_bc_result 0 "HTTP 400 invalid_grant"
        return 0
    fi
    print_message "${TEST_NUMBER}" "${TEST_COUNTER}" "HTTP ${status} error=${error}"
    oidc_bc_note "${body_file}"
    oidc_bc_result 1 "Expected HTTP 400 invalid_grant for an unknown refresh token"
    return 1
}

oidc_ap_refreshed() {
    local before=""
    local refreshes=""
    local expired=""
    local body_file="${DIAG_TEST_DIR}/account_proxy_refresh.json"
    local hdr_file="${DIAG_TEST_DIR}/account_proxy_refresh.hdr"
    local body
    local status
    local account
    local forwarded
    local token
    local after=""
    local refreshes_after=""

    print_subtest "${TEST_NUMBER}" "${TEST_COUNTER}" \
        "Account proxy refreshes an expired access token"
    mock_keycloak_reset_mode
    before=$(oidc_ap_hits || true)
    refreshes=$(oidc_ap_refresh_hits || true)
    expired=$(oidc_ap_expire || true)
    body=$(jq -n --arg path "${OIDC_AP_PATH}" '{method:"GET", path:$path}')
    status=$(oidc_ap_post "${body}" "${body_file}" "${hdr_file}")
    account=$(jq -r '.account // empty' "${body_file}" 2>/dev/null || true)
    forwarded=$(jq -r '.forwarded | tostring' "${body_file}" 2>/dev/null || true)
    token=$(jq -r '.token // empty' "${body_file}" 2>/dev/null || true)
    after=$(oidc_ap_hits || true)
    refreshes_after=$(oidc_ap_refresh_hits || true)
    # shellcheck disable=SC2310 # header check is the assertion
    if [[ "${expired}" == "1" && "${status}" == "200" && "${account}" == "ok" \
        && "${forwarded}" == "true" && "${token}" == "refreshed" \
        && "${before}" =~ ^[0-9]+$ && "${after}" == "$(( before + 1 ))" \
        && "${refreshes}" =~ ^[0-9]+$ && "${refreshes_after}" == "$(( refreshes + 1 ))" ]] \
        && "${GREP}" -iq '^cache-control:[[:space:]]*no-store' "${hdr_file}"; then
        OIDC_AP_HITS="${after}"
        oidc_bc_result 0 "HTTP 200 used the refreshed access token"
        return 0
    fi
    print_message "${TEST_NUMBER}" "${TEST_COUNTER}" \
        "expired=${expired} HTTP ${status} token=${token} hits ${before}->${after} refresh ${refreshes}->${refreshes_after}"
    oidc_bc_note "${body_file}"
    oidc_bc_result 1 "Expected HTTP 200 with the refreshed access token"
    return 1
}

oidc_ap_refresh_rejected() {
    local before=""
    local expired=""
    local body_file="${DIAG_TEST_DIR}/account_proxy_refresh_denied.json"
    local hdr_file="${DIAG_TEST_DIR}/account_proxy_refresh_denied.hdr"
    local body
    local status
    local error
    local after=""

    print_subtest "${TEST_NUMBER}" "${TEST_COUNTER}" \
        "Account proxy reports an expired IdP session"
    mock_keycloak_set_mode "invalid_grant" "" ""
    before=$(oidc_ap_hits || true)
    expired=$(oidc_ap_expire || true)
    body=$(jq -n --arg path "${OIDC_AP_PATH}" '{method:"GET", path:$path}')
    status=$(oidc_ap_post "${body}" "${body_file}" "${hdr_file}")
    error=$(jq -r '.error // empty' "${body_file}" 2>/dev/null || true)
    after=$(oidc_ap_hits || true)
    mock_keycloak_reset_mode
    if [[ "${expired}" == "1" && "${status}" == "409" && "${error}" == "idp_session_expired" \
        && "${before}" =~ ^[0-9]+$ && "${after}" == "${before}" ]]; then
        oidc_bc_result 0 "HTTP 409 idp_session_expired, upstream hit count unchanged"
        return 0
    fi
    print_message "${TEST_NUMBER}" "${TEST_COUNTER}" \
        "expired=${expired} HTTP ${status} error=${error} hits ${before}->${after}"
    oidc_bc_note "${body_file}"
    oidc_bc_result 1 "Expected HTTP 409 idp_session_expired and no upstream call"
    return 1
}

# Args:
#   $1 hydrogen binary
#   $2 results directory
run_oidc_account_tests() {
    local hydrogen_bin="$1"
    local results_dir="$2"
    local log="${DIAG_TEST_DIR}/account_proxy_server.log"
    local pid_var="ACCOUNT_PROXY_HYDROGEN_PID"
    local pid=""
    local base=""
    local hits=""

    print_message "${TEST_NUMBER}" "${TEST_COUNTER}" "${OIDC_AP_NAME}"

    # shellcheck disable=SC2310 # later cases stay skipped when prepare fails
    if ! oidc_ap_prepare; then
        return 0
    fi
    base="http://localhost:${OIDC_AP_PORT}"

    print_subtest "${TEST_NUMBER}" "${TEST_COUNTER}" "Start Hydrogen Server (account proxy)"
    # shellcheck disable=SC2310 # start failure still falls through to shutdown
    if start_hydrogen_with_pid "${OIDC_AP_CONFIG}" "${log}" 120 "${hydrogen_bin}" "${pid_var}"; then
        pid="${!pid_var}"
        if [[ -n "${pid}" ]] && ps -p "${pid}" > /dev/null 2>&1; then
            oidc_bc_result 0 "Server started with PID ${pid}"
        else
            oidc_bc_result 1 "Account proxy server PID missing after start"
        fi
    else
        oidc_bc_result 1 "Failed to start Hydrogen for the account proxy"
    fi

    if [[ "${EXIT_CODE}" -eq 0 ]]; then
        print_subtest "${TEST_NUMBER}" "${TEST_COUNTER}" "Account proxy server is ready"
        # shellcheck disable=SC2310 # readiness failure is the result
        if oidc_bc_wait_ready "${log}" 120; then
            oidc_bc_result 0 "READY FOR REQUESTS"
        else
            print_message "${TEST_NUMBER}" "${TEST_COUNTER}" "Log: ${log}"
            oidc_bc_result 1 "Database did not become ready"
        fi
    fi

    if [[ "${EXIT_CODE}" -eq 0 ]]; then
        test_oidc_callback_happy_path_end_to_end "${base}"
    fi

    if [[ "${EXIT_CODE}" -eq 0 ]]; then
        hits=$(oidc_ap_hits || true)
        if [[ -z "${hits}" ]]; then
            print_subtest "${TEST_NUMBER}" "${TEST_COUNTER}" "Account proxy mock hit counter"
            oidc_bc_result 1 "Mock did not report account-proxy hits"
        else
            # shellcheck disable=SC2310 # the case records its own result
            oidc_ap_allowed "${hits}" || true
        fi
    fi
    if [[ "${EXIT_CODE}" -eq 0 ]]; then
        # shellcheck disable=SC2310 # the case records its own result
        oidc_ap_rejected "${OIDC_AP_HITS}" || true
    fi
    if [[ "${EXIT_CODE}" -eq 0 ]]; then
        # shellcheck disable=SC2310 # the case records its own result
        oidc_ap_script "${OIDC_AP_HITS}" || true
    fi
    if [[ "${EXIT_CODE}" -eq 0 ]]; then
        # shellcheck disable=SC2310 # the case records its own result
        oidc_ap_unknown_refresh || true
    fi
    if [[ "${EXIT_CODE}" -eq 0 ]]; then
        # shellcheck disable=SC2310 # the case records its own result
        oidc_ap_refreshed || true
    fi
    if [[ "${EXIT_CODE}" -eq 0 ]]; then
        # shellcheck disable=SC2310 # the case records its own result
        oidc_ap_refresh_rejected || true
    fi

    if [[ -n "${pid}" ]] && ps -p "${pid}" > /dev/null 2>&1; then
        print_subtest "${TEST_NUMBER}" "${TEST_COUNTER}" "Stop Hydrogen Server (account proxy)"
        # shellcheck disable=SC2310 # shutdown issues are this subtest's result
        if stop_hydrogen "${pid}" "${log}" 10 5 "${results_dir}"; then
            oidc_bc_result 0 "Account proxy server stopped cleanly"
        else
            oidc_bc_result 1 "Account proxy server shutdown had issues"
        fi
        # shellcheck disable=SC2310 # TIME_WAIT is diagnostic
        check_time_wait_sockets "${OIDC_AP_PORT}" || true
    fi
    return 0
}

# Args:
#   $1 hydrogen binary
#   $2 results directory
run_oidc_backchannel_tests() {
    local hydrogen_bin="$1"
    local results_dir="$2"
    local log="${DIAG_TEST_DIR}/backchannel_server.log"
    local token_file="${DIAG_TEST_DIR}/backchannel_token.txt"
    local pid_var="BACKCHANNEL_HYDROGEN_PID"
    local pid=""
    local url=""

    print_message "${TEST_NUMBER}" "${TEST_COUNTER}" "${OIDC_BC_NAME} ${OIDC_BC_VERSION}"

    # shellcheck disable=SC2310 # later cases stay skipped when prepare fails
    if ! oidc_bc_prepare; then
        return 0
    fi
    url="http://localhost:${OIDC_BC_PORT}${OIDC_BC_PATH}"

    print_subtest "${TEST_NUMBER}" "${TEST_COUNTER}" "Start Hydrogen Server (back-channel logout)"
    # shellcheck disable=SC2310 # start failure still falls through to shutdown
    if start_hydrogen_with_pid "${OIDC_BC_CONFIG}" "${log}" 120 "${hydrogen_bin}" "${pid_var}"; then
        pid="${!pid_var}"
        if [[ -n "${pid}" ]] && ps -p "${pid}" > /dev/null 2>&1; then
            oidc_bc_result 0 "Server started with PID ${pid}"
        else
            oidc_bc_result 1 "Back-channel server PID missing after start"
        fi
    else
        oidc_bc_result 1 "Failed to start Hydrogen for back-channel logout"
    fi

    if [[ "${EXIT_CODE}" -eq 0 ]]; then
        print_subtest "${TEST_NUMBER}" "${TEST_COUNTER}" "Back-channel server is ready"
        # shellcheck disable=SC2310 # readiness failure is the result
        if oidc_bc_wait_ready "${log}" 120; then
            oidc_bc_result 0 "READY FOR REQUESTS"
        else
            print_message "${TEST_NUMBER}" "${TEST_COUNTER}" "Log: ${log}"
            oidc_bc_result 1 "Database did not become ready"
        fi
    fi

    if [[ "${EXIT_CODE}" -eq 0 ]]; then
        # shellcheck disable=SC2310 # a failed case skips the ones after it
        oidc_bc_bad_body "${url}" || true
    fi
    if [[ "${EXIT_CODE}" -eq 0 ]]; then
        # shellcheck disable=SC2310 # a failed case skips the replay
        oidc_bc_valid "${url}" "${token_file}" || true
    fi
    if [[ "${EXIT_CODE}" -eq 0 ]]; then
        # shellcheck disable=SC2310 # replay records its own result
        oidc_bc_replay "${url}" "${token_file}" || true
    fi

    if [[ -n "${pid}" ]] && ps -p "${pid}" > /dev/null 2>&1; then
        print_subtest "${TEST_NUMBER}" "${TEST_COUNTER}" "Stop Hydrogen Server (back-channel logout)"
        # shellcheck disable=SC2310 # shutdown issues are this subtest's result
        if stop_hydrogen "${pid}" "${log}" 10 5 "${results_dir}"; then
            oidc_bc_result 0 "Back-channel server stopped cleanly"
        else
            oidc_bc_result 1 "Back-channel server shutdown had issues"
        fi
        # shellcheck disable=SC2310 # TIME_WAIT is diagnostic
        check_time_wait_sockets "${OIDC_BC_PORT}" || true
    fi
    if [[ "${EXIT_CODE}" -eq 0 ]]; then
        run_oidc_account_tests "${hydrogen_bin}" "${results_dir}"
    fi
    return 0
}
