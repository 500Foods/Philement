/*
 * Load and check the optional provisioning brake and email-key refs.
 * Defaults leave account creation on today's #082 / #083 path.
 */

#include <src/hydrogen.h>

#include "config_oidc_rp_guard.h"

void config_oidc_rp_guard_defaults(OIDCRPProviderConfig *provider) {
    if (!provider) return;
    provider->provision_max_new_accounts_per_hour = 0;
    provider->provision_counter_query_ref = 0;
    provider->provision_retry_after_seconds = 900;
    provider->account_linking.email_lookup_query_ref = 0;
    provider->account_linking.email_claim_query_ref = 0;
    provider->account_linking.email_finish_query_ref = 0;
    provider->account_linking.email_contact_query_ref = 0;
}

void config_oidc_rp_guard_load(OIDCRPProviderConfig *provider, json_t *obj) {
    json_t *limit;
    json_t *linking;

    if (!provider || !json_is_object(obj)) return;
    limit = json_object_get(obj, "ProvisioningLimit");
    if (json_is_object(limit)) {
        provider->provision_max_new_accounts_per_hour = config_oidc_rp_take_int_or_default(
            limit, "MaxNewAccountsPerHour", provider->provision_max_new_accounts_per_hour);
        provider->provision_counter_query_ref = config_oidc_rp_take_int_or_default(
            limit, "CounterQueryRef", provider->provision_counter_query_ref);
        provider->provision_retry_after_seconds = config_oidc_rp_take_int_or_default(
            limit, "RetryAfterSeconds", provider->provision_retry_after_seconds);
    }
    linking = json_object_get(obj, "AccountLinking");
    if (!json_is_object(linking)) return;
    provider->account_linking.email_lookup_query_ref = config_oidc_rp_take_int_or_default(
        linking, "NormalizedEmailLookupQueryRef",
        provider->account_linking.email_lookup_query_ref);
    provider->account_linking.email_claim_query_ref = config_oidc_rp_take_int_or_default(
        linking, "EmailKeyClaimQueryRef",
        provider->account_linking.email_claim_query_ref);
    provider->account_linking.email_finish_query_ref = config_oidc_rp_take_int_or_default(
        linking, "EmailKeyFinishQueryRef",
        provider->account_linking.email_finish_query_ref);
    provider->account_linking.email_contact_query_ref = config_oidc_rp_take_int_or_default(
        linking, "ProvisionContactQueryRef",
        provider->account_linking.email_contact_query_ref);
}

void config_oidc_rp_guard_dump(const OIDCRPProviderConfig *provider) {
    if (!provider) return;
    DUMP_INT("――――Max New Accounts Per Hour", provider->provision_max_new_accounts_per_hour);
    DUMP_INT("――――Provision Counter Query", provider->provision_counter_query_ref);
    DUMP_INT("――――Provision Retry After", provider->provision_retry_after_seconds);
    DUMP_INT("――――Email Lookup Query", provider->account_linking.email_lookup_query_ref);
    DUMP_INT("――――Email Claim Query", provider->account_linking.email_claim_query_ref);
    DUMP_INT("――――Email Finish Query", provider->account_linking.email_finish_query_ref);
    DUMP_INT("――――Provision Contact Query", provider->account_linking.email_contact_query_ref);
}

bool config_oidc_rp_guard_ok(const OIDCRPProviderConfig *provider) {
    const OIDCRPAccountLinking *linking;

    if (!provider) return false;
    linking = &provider->account_linking;
    if (provider->provision_max_new_accounts_per_hour < 0 ||
        provider->provision_max_new_accounts_per_hour > 1000000) {
        log_this(SR_AUTH, "OIDC_RP ProvisioningLimit.MaxNewAccountsPerHour must be 0..1000000",
                 LOG_LEVEL_ERROR, 0);
        return false;
    }
    if (provider->provision_retry_after_seconds < 1 ||
        provider->provision_retry_after_seconds > 86400) {
        log_this(SR_AUTH, "OIDC_RP ProvisioningLimit.RetryAfterSeconds must be 1..86400",
                 LOG_LEVEL_ERROR, 0);
        return false;
    }
    if (provider->provision_counter_query_ref < 0 ||
        linking->email_lookup_query_ref < 0 ||
        linking->email_claim_query_ref < 0 ||
        linking->email_finish_query_ref < 0 ||
        linking->email_contact_query_ref < 0) {
        log_this(SR_AUTH, "OIDC_RP provisioning QueryRefs must be >= 0",
                 LOG_LEVEL_ERROR, 0);
        return false;
    }
    if (provider->provision_max_new_accounts_per_hour > 0 &&
        provider->provision_counter_query_ref <= 0) {
        log_this(SR_AUTH, "OIDC_RP ProvisioningLimit.CounterQueryRef is required when the max is set",
                 LOG_LEVEL_ERROR, 0);
        return false;
    }
    if (linking->email_claim_query_ref > 0 && linking->email_finish_query_ref <= 0) {
        log_this(SR_AUTH, "OIDC_RP AccountLinking.EmailKeyFinishQueryRef is required when claim is set",
                 LOG_LEVEL_ERROR, 0);
        return false;
    }
    return true;
}
