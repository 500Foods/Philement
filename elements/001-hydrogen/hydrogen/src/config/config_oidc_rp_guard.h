/*
 * Optional ProvisioningLimit and AccountLinking email-key config.
 * Every key is inert at its default.
 */

#ifndef CONFIG_OIDC_RP_GUARD_H
#define CONFIG_OIDC_RP_GUARD_H

#include <jansson.h>
#include <stdbool.h>

#include "config_oidc_rp.h"

void config_oidc_rp_guard_defaults(OIDCRPProviderConfig *provider);
void config_oidc_rp_guard_load(OIDCRPProviderConfig *provider, json_t *obj);
void config_oidc_rp_guard_dump(const OIDCRPProviderConfig *provider);
bool config_oidc_rp_guard_ok(const OIDCRPProviderConfig *provider);

#endif /* CONFIG_OIDC_RP_GUARD_H */
