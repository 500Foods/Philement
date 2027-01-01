#!/usr/bin/env bash
# shellcheck disable=SC2310,SC2154,SC2153 # Conditionals must not abort. Globals and HYDROGEN_BIN come from test_74_blob.sh.

# Blob coverage for tests/test_74_blob.sh.
#
# After reconcile, exercise the paths an operator hits next: cell usage,
# a single-use signed upload, and URL import. The Lua fixture is seeded
# into the migrated SQLite copy. It is not a Helium migration.

# CHANGELOG
# 1.0.0 - 2027-01-01 - Usage, signed upload, and URL import for Test 74

[[ -n "${BLOB_COVERAGE_GUARD:-}" ]] && return 0
export BLOB_COVERAGE_GUARD="true"

BLOB_COVERAGE_NAME="Blob Coverage"
BLOB_COVERAGE_VERSION="1.0.0"
print_message "${TEST_NUMBER}" "${TEST_COUNTER}" "${BLOB_COVERAGE_NAME} ${BLOB_COVERAGE_VERSION}"

BLOB_COV_PNG_URL="http://www.w3.org/assets/logos/w3c-2025-transitional/w3c-72x48.png"
BLOB_COV_PNG_FINAL="https://www.w3.org/assets/logos/w3c-2025-transitional/w3c-72x48.png"
BLOB_COV_PNG_LEN=1848

blob_cov_note() {
    local file="$1"
    local line
    line=$(jq -c '{status, error, result}' "${file}" 2>/dev/null || true)
    if [[ -z "${line}" ]]; then
        line=$(head -c 400 "${file}" 2>/dev/null || true)
    fi
    print_message "${TEST_NUMBER}" "${TEST_COUNTER}" "${line}"
}

blob_cov_write_lua() {
    local lua="${DIAG_TEST_DIR}/blob_exercise.lua"
    cat > "${lua}" <<'LUA'
local out = { ok = false }

local function finish()
    if type(H) == "table" and type(H.set_result_json) == "function" then
        H.set_result_json(out)
    end
    return 0
end

if type(H) ~= "table" or type(H.blob) ~= "table" then
    out.error = "blob_api_missing"
    return finish()
end

local action = "usage"
local store = "mail"
if type(params) == "table" then
    if type(params.action) == "string" and params.action ~= "" then
        action = params.action
    end
    if type(params.store) == "string" and params.store ~= "" then
        store = params.store
    end
end

if action == "usage" then
    local usage, err = H.blob.usage(store)
    if type(usage) ~= "table" then
        out.error = err or "usage_failed"
    else
        out.ok = true
        out.usage = usage
    end
elseif action == "mint" then
    local opts = {
        single_use = true,
        content_type = "image/png",
        ttl_seconds = 120,
        max_bytes = 2000000
    }
    if type(params) == "table" then
        if type(params.ttl_seconds) == "number" then
            opts.ttl_seconds = params.ttl_seconds
        end
        if type(params.max_bytes) == "number" then
            opts.max_bytes = params.max_bytes
        end
        if type(params.single_use) == "boolean" then
            opts.single_use = params.single_use
        end
        if type(params.content_type) == "string" and params.content_type ~= "" then
            opts.content_type = params.content_type
        end
    end
    local minted, err = H.blob.mint_upload_token(store, opts)
    if type(minted) ~= "table" then
        out.error = err or "mint_failed"
    else
        out.ok = true
        out.token = minted.token
        out.jti = minted.jti
        out.path = minted.path
        out.method = minted.method
        out.expires_at = minted.expires_at
        out.max_bytes = minted.max_bytes
        out.single_use = minted.single_use
    end
elseif action == "fetch" then
    local url = ""
    local opts = { timeout_seconds = 25 }
    if type(params) == "table" then
        if type(params.url) == "string" then
            url = params.url
        end
        if type(params.timeout_seconds) == "number" then
            opts.timeout_seconds = params.timeout_seconds
        end
        if type(params.headers) == "table" then
            opts.headers = params.headers
        end
    end
    local fetched, err, detail = H.blob.fetch(store, url, opts)
    if type(fetched) ~= "table" then
        out.error = err or "fetch_failed"
        out.detail = detail or ""
    else
        out.ok = true
        out.id = fetched.id
        out.byte_len = fetched.byte_len
        out.content_type = fetched.content_type
        out.sniffed_mime = fetched.sniffed_mime
        out.final_url = fetched.final_url
        out.redirect_count = fetched.redirect_count
        out.created = fetched.created
    end
else
    out.error = "unknown_action"
end

return finish()
LUA
    if [[ -s "${lua}" ]]; then
        printf '%s' "${lua}"
        return 0
    fi
    printf ''
    return 1
}

blob_cov_seed_once() {
    local lua="$1"
    local sql out
    if [[ "${lua}" == *"'"* ]]; then
        printf 'lua path is not safe to quote'
        return 0
    fi
    sql=$(cat <<SQL
PRAGMA busy_timeout=8000;
CREATE TEMP TABLE blob_seed AS
    SELECT * FROM scripts WHERE group_name = 'Api' AND script_name = 'Echo';
UPDATE blob_seed
   SET group_name = 'Blob',
       script_name = 'Exercise',
       invokable = 1,
       options = '{"blob":{"stores":["mail","share"]}}',
       summary = 'Test 74 blob exercise',
       code = readfile('${lua}');
INSERT INTO scripts SELECT * FROM blob_seed;
SELECT COUNT(*) FROM scripts WHERE group_name = 'Blob' AND script_name = 'Exercise';
SQL
)
    out=$(LC_ALL=C.UTF-8 sqlite3 "${SQLITE_COPY}" "${sql}" 2>&1 || true)
    # PRAGMA busy_timeout prints the timeout. The count is the last line.
    out="${out##*$'\n'}"
    out="${out//$'\r'/}"
    out="${out//[[:space:]]/}"
    printf '%s' "${out}"
}

blob_cov_restart_writer() {
    local lua="$1"
    local seeded token
    if ! stop_hydrogen "${HYDROGEN_PID}" "${SERVER_LOG}" "${SHUTDOWN_TIMEOUT}" \
        "${SHUTDOWN_ACTIVITY_TIMEOUT}" "${DIAG_TEST_DIR}"; then
        print_message "${TEST_NUMBER}" "${TEST_COUNTER}" "Stop before seed failed"
        HYDROGEN_PID=""
        return 1
    fi
    HYDROGEN_PID=""
    seeded=$(blob_cov_seed_once "${lua}")
    if [[ "${seeded}" != "1" ]]; then
        print_message "${TEST_NUMBER}" "${TEST_COUNTER}" "Seed after stop: ${seeded}"
        return 1
    fi
    SERVER_LOG="${LOGS_DIR}/test_${TEST_NUMBER}_${TIMESTAMP}_writer_seed.log"
    local temp_pid_var="HYDROGEN_PID_74_WRITER_SEED"
    if ! start_hydrogen_with_pid "${CONFIG_WRITER}" "${SERVER_LOG}" "${STARTUP_TIMEOUT}" \
        "${HYDROGEN_BIN}" "${temp_pid_var}"; then
        print_message "${TEST_NUMBER}" "${TEST_COUNTER}" "Restart after seed failed"
        return 1
    fi
    HYDROGEN_PID=$(eval "echo \${${temp_pid_var}}")
    if ! wait_for_server_ready "http://127.0.0.1:${WEB_PORT}"; then
        print_message "${TEST_NUMBER}" "${TEST_COUNTER}" "HTTP not ready after seed"
        return 1
    fi
    if ! blob_wait_ready "${SERVER_LOG}"; then
        print_message "${TEST_NUMBER}" "${TEST_COUNTER}" "Server not ready after seed"
        return 1
    fi
    token=$(blob_login "http://127.0.0.1:${WEB_PORT}" "${RESULT_DIR}/login_seed.json" || true)
    if [[ -z "${token}" ]]; then
        print_message "${TEST_NUMBER}" "${TEST_COUNTER}" "Login after seed failed"
        return 1
    fi
    JWT_TOKEN="${token}"
    return 0
}

blob_cov_seed() {
    local lua seeded
    lua=$(blob_cov_write_lua || true)
    if [[ -z "${lua}" ]]; then
        blob_result 1 "Could not write the Blob.Exercise source"
        return 1
    fi
    seeded=$(blob_cov_seed_once "${lua}")
    if [[ "${seeded}" == "1" ]]; then
        blob_result 0 "Seeded Blob.Exercise while the server was up"
        return 0
    fi
    if [[ "${seeded}" != *"locked"* && "${seeded}" != *"busy"* ]]; then
        print_message "${TEST_NUMBER}" "${TEST_COUNTER}" "Seed: ${seeded}"
        blob_result 1 "Could not seed Blob.Exercise"
        return 1
    fi
    print_message "${TEST_NUMBER}" "${TEST_COUNTER}" "SQLite was locked; seeding after shutdown"
    if blob_cov_restart_writer "${lua}"; then
        blob_result 0 "Seeded Blob.Exercise after a restart"
        return 0
    fi
    blob_result 1 "Could not seed Blob.Exercise after a restart"
    return 1
}

blob_cov_post() {
    local outfile="$1"
    local body="$2"
    blob_http POST "http://127.0.0.1:${WEB_PORT}/api/conduit/script" "${outfile}" \
        -H "Authorization: Bearer ${JWT_TOKEN}" \
        -H "Content-Type: application/json" \
        --data-binary "${body}"
}

blob_cov_expect_fetch_error() {
    local title="$1"
    local detail="$2"
    local want="$3"
    local url="$4"
    local store="$5"
    local file body status st ok err
    if [[ "${EXIT_CODE}" -ne 0 ]]; then
        return 0
    fi
    print_subtest "${TEST_NUMBER}" "${TEST_COUNTER}" "${title}"
    file="${RESULT_DIR}/fetch_${detail}.json"
    body=$(jq -n --arg url "${url}" --arg store "${store}" \
        '{script:"Blob.Exercise", wait:true, timeout_seconds:45,
          params:{action:"fetch", store:$store, url:$url, timeout_seconds:20}}')
    status=$(blob_cov_post "${file}" "${body}")
    st=$(jq -r '.status // empty' "${file}" 2>/dev/null || true)
    ok=$(jq -r '.result.ok | tostring' "${file}" 2>/dev/null || true)
    err=$(jq -r '.result.error // empty' "${file}" 2>/dev/null || true)
    if [[ "${status}" == "200" && "${st}" == "completed" && "${ok}" == "false" && "${err}" == "${want}" ]]; then
        blob_result 0 "${want}"
    else
        blob_cov_note "${file}"
        print_message "${TEST_NUMBER}" "${TEST_COUNTER}" "http=${status} status=${st} ok=${ok} error=${err}"
        blob_result 1 "Expected ${want}"
    fi
}

blob_coverage_exercise() {
    local status cell files bytes stored has_quota store
    local body file st ok err path method single max_bytes
    local upload_url put_status created object_id hex sig sz get_status

    print_subtest "${TEST_NUMBER}" "${TEST_COUNTER}" "Cell usage reports the stored 3MF"
    status=$(blob_http GET "http://127.0.0.1:${WEB_PORT}/api/blob/mail/usage" \
        "${RESULT_DIR}/usage.json" -H "Authorization: Bearer ${JWT_TOKEN}")
    store=$(jq -r '.store // empty' "${RESULT_DIR}/usage.json" 2>/dev/null || true)
    cell=$(jq -r '.cell | tostring' "${RESULT_DIR}/usage.json" 2>/dev/null || true)
    files=$(jq -r '.files | tostring' "${RESULT_DIR}/usage.json" 2>/dev/null || true)
    bytes=$(jq -r '.bytes | tostring' "${RESULT_DIR}/usage.json" 2>/dev/null || true)
    stored=$(jq -r '.stored_bytes | tostring' "${RESULT_DIR}/usage.json" 2>/dev/null || true)
    has_quota=$(jq -r 'has("quota_bytes")' "${RESULT_DIR}/usage.json" 2>/dev/null || true)
    if [[ "${status}" == "200" && "${store}" == "mail" && "${cell}" == "0" && \
          "${has_quota}" == "false" && "${files}" =~ ^[0-9]+$ && "${bytes}" =~ ^[0-9]+$ && \
          "${stored}" =~ ^[0-9]+$ && "${files}" -ge 1 && "${bytes}" -ge "${THREEMF_SIZE}" && \
          "${stored}" -ge "${bytes}" ]]; then
        blob_result 0 "cell 0, ${files} file(s), ${bytes} plaintext bytes, no quota"
    else
        blob_cov_note "${RESULT_DIR}/usage.json"
        print_message "${TEST_NUMBER}" "${TEST_COUNTER}" \
            "http=${status} store=${store} cell=${cell} files=${files} bytes=${bytes} stored=${stored} quota=${has_quota}"
        blob_result 1 "Usage did not report the stored 3MF"
    fi

    if [[ "${EXIT_CODE}" -ne 0 ]]; then
        return 0
    fi
    print_subtest "${TEST_NUMBER}" "${TEST_COUNTER}" "App config dumps URL import and signed uploads"
    status=$(blob_http GET "http://127.0.0.1:${WEB_PORT}/api/system/appconfig" \
        "${RESULT_DIR}/appconfig.txt")
    # The endpoint strips a fixed prefix from every log line, so the
    # leading characters of UrlImport and SignedUploads are not in the body.
    if [[ "${status}" == "200" ]] && \
        "${GREP}" -q "loads.Enabled: true" "${RESULT_DIR}/appconfig.txt" && \
        "${GREP}" -q "t.HostAllowlist: www.w3.org" "${RESULT_DIR}/appconfig.txt" && \
        "${GREP}" -q "t.HostDenylist: example.com" "${RESULT_DIR}/appconfig.txt" && \
        "${GREP}" -q "t.AllowedSchemes: https" "${RESULT_DIR}/appconfig.txt"; then
        blob_result 0 "Dump lists the mail import and signed-upload settings"
    else
        print_message "${TEST_NUMBER}" "${TEST_COUNTER}" "http=${status}"
        blob_result 1 "App config dump did not list the mail import settings"
    fi

    if [[ "${EXIT_CODE}" -ne 0 ]]; then
        return 0
    fi
    print_subtest "${TEST_NUMBER}" "${TEST_COUNTER}" "Seed Blob.Exercise"
    blob_cov_seed || return 0

    if [[ "${EXIT_CODE}" -ne 0 ]]; then
        return 0
    fi
    print_subtest "${TEST_NUMBER}" "${TEST_COUNTER}" "Lua usage sees the same cell"
    file="${RESULT_DIR}/lua_usage.json"
    body=$(jq -n '{script:"Blob.Exercise", wait:true, timeout_seconds:45, params:{action:"usage", store:"mail"}}')
    status=$(blob_cov_post "${file}" "${body}")
    st=$(jq -r '.status // empty' "${file}" 2>/dev/null || true)
    ok=$(jq -r '.result.ok | tostring' "${file}" 2>/dev/null || true)
    cell=$(jq -r '.result.usage.cell | tostring' "${file}" 2>/dev/null || true)
    files=$(jq -r '.result.usage.files | tostring' "${file}" 2>/dev/null || true)
    if [[ "${status}" == "200" && "${st}" == "completed" && "${ok}" == "true" && \
          "${cell}" == "0" && "${files}" =~ ^[0-9]+$ && "${files}" -ge 1 ]]; then
        blob_result 0 "H.blob.usage reported cell 0 and ${files} file(s)"
    else
        blob_cov_note "${file}"
        blob_result 1 "H.blob.usage did not report the cell"
    fi

    if [[ "${EXIT_CODE}" -ne 0 ]]; then
        return 0
    fi
    print_subtest "${TEST_NUMBER}" "${TEST_COUNTER}" "Mint a single-use PNG upload token"
    file="${RESULT_DIR}/mint.json"
    body=$(jq -n \
        '{script:"Blob.Exercise", wait:true, timeout_seconds:45,
          params:{action:"mint", store:"mail", content_type:"image/png",
                  ttl_seconds:120, max_bytes:2000000, single_use:true}}')
    status=$(blob_cov_post "${file}" "${body}")
    st=$(jq -r '.status // empty' "${file}" 2>/dev/null || true)
    ok=$(jq -r '.result.ok | tostring' "${file}" 2>/dev/null || true)
    path=$(jq -r '.result.path // empty' "${file}" 2>/dev/null || true)
    method=$(jq -r '.result.method // empty' "${file}" 2>/dev/null || true)
    single=$(jq -r '.result.single_use | tostring' "${file}" 2>/dev/null || true)
    max_bytes=$(jq -r '.result.max_bytes | tostring' "${file}" 2>/dev/null || true)
    if [[ "${status}" == "200" && "${st}" == "completed" && "${ok}" == "true" && \
          "${path}" == /api/blob/upload/v1.* && "${method}" == "PUT" && \
          "${single}" == "true" && "${max_bytes}" == "2000000" ]]; then
        blob_result 0 "Token path ${path%%v1.*}v1…"
    else
        blob_cov_note "${file}"
        print_message "${TEST_NUMBER}" "${TEST_COUNTER}" \
            "http=${status} status=${st} ok=${ok} method=${method} single=${single} max=${max_bytes} path=${path}"
        blob_result 1 "Mint did not return a single-use PUT path"
        return 0
    fi
    upload_url="http://127.0.0.1:${WEB_PORT}${path}"

    print_subtest "${TEST_NUMBER}" "${TEST_COUNTER}" "POST on an upload token is refused"
    status=$(blob_http POST "${upload_url}" "${RESULT_DIR}/upload_post.json" \
        -H "Content-Type: image/png" --data-binary "")
    err=$(jq -r '.error // empty' "${RESULT_DIR}/upload_post.json" 2>/dev/null || true)
    if [[ "${status}" == "405" && "${err}" == "method_not_allowed" ]]; then
        blob_result 0 "POST returned 405"
    else
        blob_cov_note "${RESULT_DIR}/upload_post.json"
        blob_result 1 "POST returned ${status} ${err}"
    fi

    if [[ "${EXIT_CODE}" -ne 0 ]]; then
        return 0
    fi
    print_subtest "${TEST_NUMBER}" "${TEST_COUNTER}" "Empty signed upload does not consume the token"
    status=$(blob_http PUT "${upload_url}" "${RESULT_DIR}/upload_empty.json" \
        -H "Content-Type: image/png" --data-binary "")
    err=$(jq -r '.error // empty' "${RESULT_DIR}/upload_empty.json" 2>/dev/null || true)
    if [[ "${status}" == "400" && "${err}" == "empty_body" ]]; then
        blob_result 0 "Empty body returned 400"
    else
        blob_cov_note "${RESULT_DIR}/upload_empty.json"
        blob_result 1 "Empty body returned ${status} ${err}"
    fi

    if [[ "${EXIT_CODE}" -ne 0 ]]; then
        return 0
    fi
    print_subtest "${TEST_NUMBER}" "${TEST_COUNTER}" "Signed upload rejects bytes that are not a PNG"
    printf 'this is not a png\n' > "${RESULT_DIR}/not-a-png.txt"
    status=$(blob_http PUT "${upload_url}" "${RESULT_DIR}/upload_text.json" \
        -H "Content-Type: image/png" --data-binary "@${RESULT_DIR}/not-a-png.txt")
    err=$(jq -r '.error // empty' "${RESULT_DIR}/upload_text.json" 2>/dev/null || true)
    if [[ "${status}" == "415" && "${err}" == "unsupported_media_type" ]]; then
        blob_result 0 "Text bytes returned 415 and the token stayed usable"
    else
        blob_cov_note "${RESULT_DIR}/upload_text.json"
        blob_result 1 "Text bytes returned ${status} ${err}"
    fi

    if [[ "${EXIT_CODE}" -ne 0 ]]; then
        return 0
    fi
    print_subtest "${TEST_NUMBER}" "${TEST_COUNTER}" "Signed upload stores sample.png"
    put_status=$(blob_http PUT "${upload_url}" "${RESULT_DIR}/upload_png.json" \
        -H "Content-Type: image/png" --data-binary "@${PNG_FILE}")
    created=$(jq -r '.created | tostring' "${RESULT_DIR}/upload_png.json" 2>/dev/null || true)
    object_id=$(jq -r '.id // empty' "${RESULT_DIR}/upload_png.json" 2>/dev/null || true)
    get_status=$(blob_http GET "http://127.0.0.1:${WEB_PORT}/api/blob/mail/${PNG_HEX}" \
        "${RESULT_DIR}/upload_png.bin" -H "Authorization: Bearer ${JWT_TOKEN}")
    if { [[ "${put_status}" == "201" && "${created}" == "true" ]] || \
         [[ "${put_status}" == "200" && "${created}" == "false" ]]; } && \
        [[ "${object_id}" == "sha256:${PNG_HEX}" && "${get_status}" == "200" ]] && \
        cmp -s "${PNG_FILE}" "${RESULT_DIR}/upload_png.bin"; then
        blob_result 0 "Signed PUT returned ${put_status} and GET matched sample.png"
    else
        blob_cov_note "${RESULT_DIR}/upload_png.json"
        print_message "${TEST_NUMBER}" "${TEST_COUNTER}" \
            "put=${put_status} created=${created} id=${object_id} get=${get_status}"
        blob_result 1 "Signed upload did not store sample.png"
    fi

    if [[ "${EXIT_CODE}" -ne 0 ]]; then
        return 0
    fi
    print_subtest "${TEST_NUMBER}" "${TEST_COUNTER}" "Second signed upload is rejected"
    status=$(blob_http PUT "${upload_url}" "${RESULT_DIR}/upload_replay.json" \
        -H "Content-Type: image/png" --data-binary "@${PNG_FILE}")
    err=$(jq -r '.error // empty' "${RESULT_DIR}/upload_replay.json" 2>/dev/null || true)
    if [[ "${status}" == "409" && "${err}" == "token_already_used" ]]; then
        blob_result 0 "Replay returned 409"
    else
        blob_cov_note "${RESULT_DIR}/upload_replay.json"
        blob_result 1 "Replay returned ${status} ${err}"
    fi

    if [[ "${EXIT_CODE}" -ne 0 ]]; then
        return 0
    fi
    print_subtest "${TEST_NUMBER}" "${TEST_COUNTER}" "Import the W3C PNG through the HTTP redirect"
    file="${RESULT_DIR}/fetch_png.json"
    body=$(jq -n --arg url "${BLOB_COV_PNG_URL}" \
        '{script:"Blob.Exercise", wait:true, timeout_seconds:45,
          params:{action:"fetch", store:"mail", url:$url, timeout_seconds:25,
                  headers:{Accept:"image/png"}}}')
    status=$(blob_cov_post "${file}" "${body}")
    st=$(jq -r '.status // empty' "${file}" 2>/dev/null || true)
    ok=$(jq -r '.result.ok | tostring' "${file}" 2>/dev/null || true)
    object_id=$(jq -r '.result.id // empty' "${file}" 2>/dev/null || true)
    bytes=$(jq -r '.result.byte_len | tostring' "${file}" 2>/dev/null || true)
    err=$(jq -r '.result.sniffed_mime // empty' "${file}" 2>/dev/null || true)
    path=$(jq -r '.result.final_url // empty' "${file}" 2>/dev/null || true)
    files=$(jq -r '.result.redirect_count | tostring' "${file}" 2>/dev/null || true)
    created=$(jq -r '.result.created | tostring' "${file}" 2>/dev/null || true)
    hex="${object_id#sha256:}"
    get_status="000"
    sig=""
    sz=""
    if [[ "${#hex}" -eq 64 && "${object_id}" == "sha256:${hex}" ]]; then
        get_status=$(blob_http GET "http://127.0.0.1:${WEB_PORT}/api/blob/mail/${hex}" \
            "${RESULT_DIR}/fetch_png.bin" -H "Authorization: Bearer ${JWT_TOKEN}")
        sig=$(od -An -tx1 -N 8 "${RESULT_DIR}/fetch_png.bin" 2>/dev/null || true)
        sig="${sig//[[:space:]]/}"
        sz=$(stat -c%s "${RESULT_DIR}/fetch_png.bin" 2>/dev/null || true)
    fi
    if [[ "${status}" == "200" && "${st}" == "completed" && "${ok}" == "true" && \
          "${bytes}" == "${BLOB_COV_PNG_LEN}" && "${err}" == "image/png" && \
          "${path}" == "${BLOB_COV_PNG_FINAL}" && "${files}" -ge 1 && \
          "${created}" == "true" && "${get_status}" == "200" && \
          "${sig}" == "89504e470d0a1a0a" && "${sz}" == "${BLOB_COV_PNG_LEN}" ]]; then
        blob_result 0 "Imported ${BLOB_COV_PNG_LEN} bytes after ${files} redirect(s)"
    else
        blob_cov_note "${file}"
        print_message "${TEST_NUMBER}" "${TEST_COUNTER}" \
            "http=${status} status=${st} ok=${ok} id=${object_id} bytes=${bytes} mime=${err} redirects=${files} created=${created} final=${path} get=${get_status} sig=${sig} size=${sz}"
        blob_result 1 "W3C PNG import failed"
    fi

    blob_cov_expect_fetch_error "Import refuses a host that is not allowlisted" \
        "allow" "host_denied" "https://example.net/" "mail"
    blob_cov_expect_fetch_error "Import refuses a denylisted host before connecting" \
        "deny" "host_denied" "https://example.com/" "mail"
    blob_cov_expect_fetch_error "Import refuses a loopback address" \
        "loop" "ssrf_blocked" "http://127.0.0.1/" "mail"
    blob_cov_expect_fetch_error "Import refuses a file URL" \
        "file" "invalid_url" "file:///etc/hostname" "mail"
    blob_cov_expect_fetch_error "Import of an HTML page is not a PNG" \
        "html" "unsupported_media_type" "https://www.w3.org/" "mail"
    blob_cov_expect_fetch_error "Share store has URL import disabled" \
        "share" "url_import_disabled" "${BLOB_COV_PNG_URL}" "share"
}
