/*
 * Unity tests for the provisioning brake and normalized-email claim.
 * Maps to src/api/auth/oidc_rp/oidc_rp_link_guard.c.
 */

#include <src/hydrogen.h>
#include <unity.h>

#include <src/api/auth/auth_service.h>
#include <src/api/auth/oidc_rp/oidc_rp_idtoken.h>
#include <src/api/auth/oidc_rp/oidc_rp_link.h>
#include <src/api/auth/oidc_rp/oidc_rp_link_guard.h>
#include <src/config/config_oidc_rp.h>

#include <stdio.h>
#include <string.h>

#define CALL_CAP 16

typedef struct GuardCall {
    int ref;
    char email_key[128];
    char claim_token[40];
    char email[128];
    int accountid;
    bool has_accountid;
    int window;
    bool has_window;
} GuardCall;

static GuardCall g_calls[CALL_CAP];
static int g_n;
static bool g_ok[CALL_CAP];
static const char *g_body[CALL_CAP];
static int g_script_n;
static int g_null_slot;

static void test_normalize_vectors(void);
static void test_lookup_configured_ref(void);
static void test_lookup_ambiguous_and_miss(void);
static void test_lookup_query_error_is_minus_two(void);
static void test_lookup_bad_email_is_a_miss(void);
static void test_lookup_ref_zero_uses_082(void);
static void test_keys_absent_keeps_today(void);
static void test_claim_won_provisions_once(void);
static void test_claim_lost_links_owner(void);
static void test_placeholder_waits_then_links(void);
static void test_brake_closed_deletes_placeholder(void);
static void test_counter_error_fails_closed(void);
static void test_083_failure_deletes_placeholder(void);
static void test_finish_failure_is_link_failed(void);
static void test_contact_failure_is_link_failed(void);
static void test_unnormalizable_claim_fails_closed(void);

static const char *param_str(json_t *params, const char *key) {
    json_t *group;
    json_t *value;

    group = json_object_get(params, "STRING");
    value = group ? json_object_get(group, key) : NULL;
    return json_is_string(value) ? json_string_value(value) : NULL;
}

static void note_call(int ref, json_t *params) {
    GuardCall *call;
    const char *text;
    json_t *group;
    json_t *value;

    if (g_n >= CALL_CAP) return;
    call = &g_calls[g_n];
    g_n++;
    memset(call, 0, sizeof(*call));
    call->ref = ref;
    call->accountid = -1;
    text = param_str(params, "EMAIL_KEY");
    if (text) snprintf(call->email_key, sizeof(call->email_key), "%s", text);
    text = param_str(params, "CLAIM_TOKEN");
    if (text) snprintf(call->claim_token, sizeof(call->claim_token), "%s", text);
    text = param_str(params, "EMAIL");
    if (text) snprintf(call->email, sizeof(call->email), "%s", text);
    group = json_object_get(params, "INTEGER");
    value = group ? json_object_get(group, "ACCOUNTID") : NULL;
    if (json_is_integer(value)) {
        call->has_accountid = true;
        call->accountid = (int)json_integer_value(value);
    }
    value = group ? json_object_get(group, "WINDOW_SECONDS") : NULL;
    if (json_is_integer(value)) {
        call->has_window = true;
        call->window = (int)json_integer_value(value);
    }
}

static QueryResult *seam_fn(int query_ref, const char *database, json_t *params) {
    QueryResult *result;
    int slot;
    char echoed[192];
    const char *body;

    (void)database;
    note_call(query_ref, params);
    slot = g_n - 1;
    if (slot == g_null_slot || slot >= g_script_n) return NULL;
    result = calloc(1, sizeof(*result));
    if (!result) return NULL;
    result->success = g_ok[slot];
    body = g_body[slot];
    if (body && strcmp(body, "ECHO") == 0) {
        snprintf(echoed, sizeof(echoed),
                 "[{\"account_id\":0,\"inserted\":0,\"claim_token\":\"%s\"}]",
                 g_calls[slot].claim_token);
        result->data_json = strdup(echoed);
    } else if (body) {
        result->data_json = strdup(body);
    }
    if (!result->success) result->error_message = strdup("fail");
    return result;
}

static void push_body(bool ok, const char *body) {
    g_ok[g_script_n] = ok;
    g_body[g_script_n] = body;
    g_script_n++;
}

static const GuardCall *nth_ref(int ref, int index) {
    int seen = 0;
    int i;

    for (i = 0; i < g_n; i++) {
        if (g_calls[i].ref != ref) continue;
        if (seen == index) return &g_calls[i];
        seen++;
    }
    return NULL;
}

static OidcRpIdTokenClaims make_claims(const char *email) {
    OidcRpIdTokenClaims claims;

    memset(&claims, 0, sizeof(claims));
    claims.iss = (char *)"https://idp.example";
    claims.sub = (char *)"subject-1";
    claims.email = (char *)email;
    claims.email_verified = true;
    return claims;
}

static void arm_provider(OIDCRPProviderConfig *provider, bool with_keys) {
    memset(provider, 0, sizeof(*provider));
    provider->name = (char *)"example";
    if (!with_keys) return;
    provider->provision_max_new_accounts_per_hour = 100;
    provider->provision_counter_query_ref = 4656;
    provider->provision_retry_after_seconds = 300;
    provider->account_linking.email_lookup_query_ref = 4657;
    provider->account_linking.email_claim_query_ref = 4658;
    provider->account_linking.email_finish_query_ref = 4659;
    provider->account_linking.email_contact_query_ref = 4660;
}

static void push_provision_tail(void) {
    push_body(true, "[{\"new_accounts\":1}]");
    push_body(true, "[{\"account_id\":77}]");
    push_body(true, "[]");
    push_body(true, "[{\"identity_id\":5}]");
    push_body(true, "[]");
    push_body(true, "[]");
    push_body(true, "[]");
}

void setUp(void) {
    memset(g_calls, 0, sizeof(g_calls));
    memset(g_ok, 0, sizeof(g_ok));
    memset(g_body, 0, sizeof(g_body));
    g_n = 0;
    g_script_n = 0;
    g_null_slot = -1;
    oidc_rp_link_test_set_query_fn(seam_fn);
}

void tearDown(void) {
    oidc_rp_link_test_clear_query_fn();
}

static void test_normalize_vectors(void) {
    char *value;

    value = oidc_rp_normalize_email("Andrew+x@Example.COM");
    TEST_ASSERT_EQUAL_STRING("andrew@example.com", value);
    free(value);
    value = oidc_rp_normalize_email("a.b+c@gmail.com");
    TEST_ASSERT_EQUAL_STRING("ab@gmail.com", value);
    free(value);
    value = oidc_rp_normalize_email("A.B@googlemail.com");
    TEST_ASSERT_EQUAL_STRING("ab@gmail.com", value);
    free(value);
    value = oidc_rp_normalize_email("  a.b@example.com  ");
    TEST_ASSERT_EQUAL_STRING("a.b@example.com", value);
    free(value);
    TEST_ASSERT_NULL(oidc_rp_normalize_email("+x@example.com"));
    TEST_ASSERT_NULL(oidc_rp_normalize_email("no-at-sign"));
    TEST_ASSERT_NULL(oidc_rp_normalize_email(NULL));
}

static void test_lookup_configured_ref(void) {
    OIDCRPProviderConfig provider;
    int account_id = -1;
    int rows;

    arm_provider(&provider, true);
    push_body(true, "[{\"account_id\":9}]");
    rows = oidc_rp_link_lookup_email(&provider, "A.B+c@googlemail.com",
                                     "Lithium", &account_id);
    TEST_ASSERT_EQUAL_INT(1, rows);
    TEST_ASSERT_EQUAL_INT(9, account_id);
    TEST_ASSERT_EQUAL_INT(1, g_n);
    TEST_ASSERT_EQUAL_INT(4657, g_calls[0].ref);
    TEST_ASSERT_EQUAL_STRING("ab@gmail.com", g_calls[0].email_key);
}

static void test_lookup_ambiguous_and_miss(void) {
    OIDCRPProviderConfig provider;
    int account_id = -1;
    int rows;

    arm_provider(&provider, true);
    push_body(true, "[{\"account_id\":1},{\"ACCOUNT_ID\":2}]");
    rows = oidc_rp_link_lookup_email(&provider, "a@example.com", "Lithium", &account_id);
    TEST_ASSERT_EQUAL_INT(2, rows);
    TEST_ASSERT_EQUAL_INT(-1, account_id);

    g_n = 0;
    g_script_n = 0;
    push_body(true, "[]");
    rows = oidc_rp_link_lookup_email(&provider, "a@example.com", "Lithium", &account_id);
    TEST_ASSERT_EQUAL_INT(0, rows);
}

static void test_lookup_query_error_is_minus_two(void) {
    OIDCRPProviderConfig provider;
    int account_id = -1;

    arm_provider(&provider, true);
    push_body(false, NULL);
    TEST_ASSERT_EQUAL_INT(-2, oidc_rp_link_lookup_email(&provider, "a@example.com",
                                                        "Lithium", &account_id));
    g_n = 0;
    g_script_n = 0;
    g_null_slot = 0;
    push_body(true, "[]");
    TEST_ASSERT_EQUAL_INT(-2, oidc_rp_link_lookup_email(&provider, "a@example.com",
                                                        "Lithium", &account_id));
    g_n = 0;
    g_script_n = 0;
    g_null_slot = -1;
    push_body(true, "[{\"account_id\":\"nope\"}]");
    TEST_ASSERT_EQUAL_INT(-2, oidc_rp_link_lookup_email(&provider, "a@example.com",
                                                        "Lithium", &account_id));
}

static void test_lookup_bad_email_is_a_miss(void) {
    OIDCRPProviderConfig provider;
    int account_id = 4;

    arm_provider(&provider, true);
    TEST_ASSERT_EQUAL_INT(0, oidc_rp_link_lookup_email(&provider, "+x@example.com",
                                                       "Lithium", &account_id));
    TEST_ASSERT_EQUAL_INT(0, g_n);
    TEST_ASSERT_EQUAL_INT(-1, account_id);
}

static void test_lookup_ref_zero_uses_082(void) {
    OIDCRPProviderConfig provider;
    int account_id = -1;

    arm_provider(&provider, false);
    push_body(true, "[{\"account_id\":3}]");
    TEST_ASSERT_EQUAL_INT(1, oidc_rp_link_lookup_email(&provider, "A@Example.com",
                                                       "Lithium", &account_id));
    TEST_ASSERT_EQUAL_INT(3, account_id);
    TEST_ASSERT_EQUAL_INT(82, g_calls[0].ref);
}

static void test_keys_absent_keeps_today(void) {
    OIDCRPProviderConfig provider;
    OidcRpIdTokenClaims claims = make_claims("ada@example.com");
    account_info_t *account = NULL;
    OidcRpLinkResult result;

    arm_provider(&provider, false);
    push_body(true, "[{\"account_id\":77}]");
    push_body(true, "[{\"identity_id\":5}]");
    push_body(true, "[]");
    push_body(true, "[]");
    result = oidc_rp_link_create_account(&provider, &claims, "Lithium", &account);
    TEST_ASSERT_EQUAL(OIDC_RP_LINK_OK, result);
    TEST_ASSERT_NOT_NULL(account);
    TEST_ASSERT_EQUAL_INT(77, account->id);
    TEST_ASSERT_TRUE(account->oidc_provisioned_now);
    TEST_ASSERT_EQUAL_INT(4, g_n);
    TEST_ASSERT_EQUAL_INT(83, g_calls[0].ref);
    TEST_ASSERT_EQUAL_INT(81, g_calls[1].ref);
    TEST_ASSERT_EQUAL_INT(143, g_calls[2].ref);
    TEST_ASSERT_EQUAL_INT(84, g_calls[3].ref);
    free_account_info(account);
}

static void test_claim_won_provisions_once(void) {
    OIDCRPProviderConfig provider;
    OidcRpIdTokenClaims claims = make_claims("Andrew+x@Example.COM");
    account_info_t *account = NULL;
    const GuardCall *claim;
    const GuardCall *finish;
    const GuardCall *contact;
    const GuardCall *counter;
    int provisions = 0;
    int i;

    arm_provider(&provider, true);
    push_body(true, "ECHO");
    push_provision_tail();
    TEST_ASSERT_EQUAL(OIDC_RP_LINK_OK,
                      oidc_rp_link_create_account(&provider, &claims, "Lithium", &account));
    TEST_ASSERT_NOT_NULL(account);
    TEST_ASSERT_EQUAL_INT(77, account->id);
    TEST_ASSERT_TRUE(account->oidc_provisioned_now);
    claim = nth_ref(4658, 0);
    finish = nth_ref(4659, 0);
    contact = nth_ref(4660, 0);
    counter = nth_ref(4656, 0);
    TEST_ASSERT_NOT_NULL(claim);
    TEST_ASSERT_NOT_NULL(finish);
    TEST_ASSERT_NOT_NULL(contact);
    TEST_ASSERT_NOT_NULL(counter);
    TEST_ASSERT_EQUAL_STRING("andrew@example.com", claim->email_key);
    TEST_ASSERT_TRUE(claim->claim_token[0] != '\0');
    TEST_ASSERT_EQUAL_STRING(claim->email_key, finish->email_key);
    TEST_ASSERT_EQUAL_STRING(claim->claim_token, finish->claim_token);
    TEST_ASSERT_TRUE(finish->has_accountid);
    TEST_ASSERT_EQUAL_INT(77, finish->accountid);
    TEST_ASSERT_TRUE(counter->has_window);
    TEST_ASSERT_EQUAL_INT(3600, counter->window);
    TEST_ASSERT_EQUAL_STRING("Andrew+x@Example.COM", contact->email);
    TEST_ASSERT_EQUAL_INT(77, contact->accountid);
    for (i = 0; i < g_n; i++) {
        if (g_calls[i].ref == 83) provisions++;
    }
    TEST_ASSERT_EQUAL_INT(1, provisions);
    TEST_ASSERT_EQUAL_INT(8, g_n);
    free_account_info(account);
}

static void test_claim_lost_links_owner(void) {
    OIDCRPProviderConfig provider;
    OidcRpIdTokenClaims claims = make_claims("ada@example.com");
    account_info_t *account = NULL;

    arm_provider(&provider, true);
    push_body(true, "[{\"account_id\":42,\"inserted\":0,\"claim_token\":\"other\"}]");
    push_body(true, "[{\"identity_id\":8}]");
    push_body(true, "[]");
    TEST_ASSERT_EQUAL(OIDC_RP_LINK_OK,
                      oidc_rp_link_create_account(&provider, &claims, "Lithium", &account));
    TEST_ASSERT_NOT_NULL(account);
    TEST_ASSERT_EQUAL_INT(42, account->id);
    TEST_ASSERT_FALSE(account->oidc_provisioned_now);
    TEST_ASSERT_EQUAL_INT(3, g_n);
    TEST_ASSERT_EQUAL_INT(4658, g_calls[0].ref);
    TEST_ASSERT_EQUAL_INT(81, g_calls[1].ref);
    TEST_ASSERT_EQUAL_INT(84, g_calls[2].ref);
    free_account_info(account);
}

static void test_placeholder_waits_then_links(void) {
    OIDCRPProviderConfig provider;
    OidcRpIdTokenClaims claims = make_claims("ada@example.com");
    account_info_t *account = NULL;

    arm_provider(&provider, true);
    push_body(true, "[{\"account_id\":0,\"inserted\":0,\"claim_token\":\"other\"}]");
    push_body(true, "[{\"account_id\":42,\"inserted\":0,\"claim_token\":\"other\"}]");
    push_body(true, "[{\"identity_id\":8}]");
    push_body(true, "[]");
    TEST_ASSERT_EQUAL(OIDC_RP_LINK_OK,
                      oidc_rp_link_create_account(&provider, &claims, "Lithium", &account));
    TEST_ASSERT_NOT_NULL(account);
    TEST_ASSERT_EQUAL_INT(42, account->id);
    TEST_ASSERT_EQUAL_INT(4, g_n);
    TEST_ASSERT_EQUAL_INT(4658, g_calls[0].ref);
    TEST_ASSERT_EQUAL_INT(4658, g_calls[1].ref);
    TEST_ASSERT_EQUAL_INT(81, g_calls[2].ref);
    TEST_ASSERT_NULL(nth_ref(83, 0));
    TEST_ASSERT_NULL(nth_ref(4656, 0));
    free_account_info(account);
}

static void test_brake_closed_deletes_placeholder(void) {
    OIDCRPProviderConfig provider;
    OidcRpIdTokenClaims claims = make_claims("ada@example.com");
    account_info_t *account = NULL;
    const GuardCall *finish;

    arm_provider(&provider, true);
    provider.provision_max_new_accounts_per_hour = 10;
    push_body(true, "[{\"account_id\":0,\"inserted\":1,\"claim_token\":\"held\"}]");
    push_body(true, "[{\"new_accounts\":10}]");
    push_body(true, "[]");
    TEST_ASSERT_EQUAL(OIDC_RP_LINK_SIGNUP_PAUSED,
                      oidc_rp_link_create_account(&provider, &claims, "Lithium", &account));
    TEST_ASSERT_NULL(account);
    finish = nth_ref(4659, 0);
    TEST_ASSERT_NOT_NULL(finish);
    TEST_ASSERT_EQUAL_INT(0, finish->accountid);
    TEST_ASSERT_NULL(nth_ref(83, 0));
}

static void test_counter_error_fails_closed(void) {
    OIDCRPProviderConfig provider;
    OidcRpIdTokenClaims claims = make_claims("ada@example.com");
    account_info_t *account = NULL;
    const GuardCall *finish;

    arm_provider(&provider, true);
    push_body(true, "[{\"account_id\":0,\"inserted\":1,\"claim_token\":\"held\"}]");
    push_body(true, "[]");
    g_null_slot = 1;
    g_script_n = 3;
    g_ok[2] = true;
    g_body[2] = "[]";
    TEST_ASSERT_EQUAL(OIDC_RP_LINK_SIGNUP_PAUSED,
                      oidc_rp_link_create_account(&provider, &claims, "Lithium", &account));
    TEST_ASSERT_NULL(account);
    finish = nth_ref(4659, 0);
    TEST_ASSERT_NOT_NULL(finish);
    TEST_ASSERT_EQUAL_INT(0, finish->accountid);
}

static void test_083_failure_deletes_placeholder(void) {
    OIDCRPProviderConfig provider;
    OidcRpIdTokenClaims claims = make_claims("ada@example.com");
    account_info_t *account = NULL;
    const GuardCall *finish;

    arm_provider(&provider, true);
    push_body(true, "[{\"account_id\":0,\"inserted\":1,\"claim_token\":\"held\"}]");
    push_body(true, "[{\"new_accounts\":1}]");
    push_body(false, NULL);
    push_body(true, "[]");
    TEST_ASSERT_EQUAL(OIDC_RP_LINK_DB_ERROR,
                      oidc_rp_link_create_account(&provider, &claims, "Lithium", &account));
    TEST_ASSERT_NULL(account);
    finish = nth_ref(4659, 0);
    TEST_ASSERT_NOT_NULL(finish);
    TEST_ASSERT_EQUAL_INT(0, finish->accountid);
}

static void test_finish_failure_is_link_failed(void) {
    OIDCRPProviderConfig provider;
    OidcRpIdTokenClaims claims = make_claims("ada@example.com");
    account_info_t *account = NULL;
    const GuardCall *first;
    const GuardCall *second;

    arm_provider(&provider, true);
    push_body(true, "[{\"account_id\":0,\"inserted\":1,\"claim_token\":\"held\"}]");
    push_body(true, "[{\"new_accounts\":1}]");
    push_body(true, "[{\"account_id\":77}]");
    push_body(false, NULL);
    push_body(true, "[]");
    TEST_ASSERT_EQUAL(OIDC_RP_LINK_LINK_FAILED,
                      oidc_rp_link_create_account(&provider, &claims, "Lithium", &account));
    TEST_ASSERT_NULL(account);
    first = nth_ref(4659, 0);
    second = nth_ref(4659, 1);
    TEST_ASSERT_NOT_NULL(first);
    TEST_ASSERT_NOT_NULL(second);
    TEST_ASSERT_EQUAL_INT(77, first->accountid);
    TEST_ASSERT_EQUAL_INT(0, second->accountid);
}

static void test_contact_failure_is_link_failed(void) {
    OIDCRPProviderConfig provider;
    OidcRpIdTokenClaims claims = make_claims("Ada@Example.com");
    account_info_t *account = NULL;
    const GuardCall *contact;

    arm_provider(&provider, true);
    push_body(true, "ECHO");
    push_body(true, "[{\"new_accounts\":1}]");
    push_body(true, "[{\"account_id\":77}]");
    push_body(true, "[]");
    push_body(true, "[{\"identity_id\":5}]");
    push_body(true, "[]");
    push_body(true, "[]");
    push_body(false, NULL);
    TEST_ASSERT_EQUAL(OIDC_RP_LINK_LINK_FAILED,
                      oidc_rp_link_create_account(&provider, &claims, "Lithium", &account));
    TEST_ASSERT_NULL(account);
    contact = nth_ref(4660, 0);
    TEST_ASSERT_NOT_NULL(contact);
    TEST_ASSERT_EQUAL_STRING("Ada@Example.com", contact->email);
    TEST_ASSERT_EQUAL_INT(77, contact->accountid);
}

static void test_unnormalizable_claim_fails_closed(void) {
    OIDCRPProviderConfig provider;
    OidcRpIdTokenClaims claims = make_claims("+x@example.com");
    account_info_t *account = NULL;

    arm_provider(&provider, true);
    TEST_ASSERT_EQUAL(OIDC_RP_LINK_LINK_FAILED,
                      oidc_rp_link_create_account(&provider, &claims, "Lithium", &account));
    TEST_ASSERT_NULL(account);
    TEST_ASSERT_EQUAL_INT(0, g_n);
}

int main(void) {
    UNITY_BEGIN();
    RUN_TEST(test_normalize_vectors);
    RUN_TEST(test_lookup_configured_ref);
    RUN_TEST(test_lookup_ambiguous_and_miss);
    RUN_TEST(test_lookup_query_error_is_minus_two);
    RUN_TEST(test_lookup_bad_email_is_a_miss);
    RUN_TEST(test_lookup_ref_zero_uses_082);
    RUN_TEST(test_keys_absent_keeps_today);
    RUN_TEST(test_claim_won_provisions_once);
    RUN_TEST(test_claim_lost_links_owner);
    RUN_TEST(test_placeholder_waits_then_links);
    RUN_TEST(test_brake_closed_deletes_placeholder);
    RUN_TEST(test_counter_error_fails_closed);
    RUN_TEST(test_083_failure_deletes_placeholder);
    RUN_TEST(test_finish_failure_is_link_failed);
    RUN_TEST(test_contact_failure_is_link_failed);
    RUN_TEST(test_unnormalizable_claim_fails_closed);
    return UNITY_END();
}
