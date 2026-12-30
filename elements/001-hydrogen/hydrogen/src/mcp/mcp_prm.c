#include <src/hydrogen.h>
#include <src/mcp/mcp_prm.h>
#include <src/mcp/mcp_auth.h>

#include <jansson.h>
#include <string.h>

char *mcp_prm_build(const MCPConfig *cfg, const AppConfig *app) {
    json_t *root;
    json_t *servers;
    json_t *algs;
    json_t *methods;
    char *out;
    const char *resource;

    root = json_object();
    servers = json_array();
    algs = json_array();
    methods = json_array();
    if (!root || !servers || !algs || !methods) {
        if (root) {
            json_decref(root);
        }
        if (servers) {
            json_decref(servers);
        }
        if (algs) {
            json_decref(algs);
        }
        if (methods) {
            json_decref(methods);
        }
        return NULL;
    }

    resource = mcp_auth_resource(cfg);
    json_object_set_new(root, "resource", json_string(resource ? resource : ""));
    json_array_append_new(methods, json_string("header"));
    json_object_set_new(root, "bearer_methods_supported", methods);

    if (!cfg || cfg->AcceptHydrogenJWT) {
        json_array_append_new(algs, json_string("HS256"));
    }
    if (cfg && (cfg->AcceptOidcIdP || cfg->AcceptOidcRp)) {
        json_array_append_new(algs, json_string("RS256"));
    }
    json_object_set_new(root, "resource_signing_alg_values_supported", algs);

    if (cfg && cfg->AcceptOidcIdP && app && app->oidc.enabled &&
        app->oidc.issuer && app->oidc.issuer[0] != '\0') {
        json_array_append_new(servers, json_string(app->oidc.issuer));
    }
    if (cfg && cfg->AcceptOidcRp && app) {
        size_t i;
        for (i = 0; i < app->oidc_rp.provider_count; i++) {
            const char *iss = app->oidc_rp.providers[i].issuer;
            if (iss && iss[0] != '\0') {
                json_array_append_new(servers, json_string(iss));
            }
        }
    }
    json_object_set_new(root, "authorization_servers", servers);

    if (cfg) {
        const char *const *list = NULL;
        size_t count = 0;

        if (cfg->ScopesSupportedCount > 0) {
            list = (const char *const *)cfg->ScopesSupported;
            count = cfg->ScopesSupportedCount;
        } else if (cfg->RequiredScopeCount > 0) {
            list = (const char *const *)cfg->RequiredScopes;
            count = cfg->RequiredScopeCount;
        }
        if (list && count > 0) {
            json_t *scopes = json_array();

            if (scopes) {
                size_t i;

                for (i = 0; i < count && i < MCP_MAX_REQUIRED_SCOPES; i++) {
                    if (list[i] && list[i][0] != '\0') {
                        json_array_append_new(scopes, json_string(list[i]));
                    }
                }
                if (json_array_size(scopes) > 0) {
                    json_object_set_new(root, "scopes_supported", scopes);
                } else {
                    json_decref(scopes);
                }
            }
        }
    }

    out = json_dumps(root, JSON_COMPACT);
    json_decref(root);
    return out;
}

size_t mcp_prm_authorization_server_count(const MCPConfig *cfg, const AppConfig *app) {
    size_t count = 0;

    if (!cfg || !app) {
        return 0;
    }
    if (cfg->AcceptOidcIdP && app->oidc.enabled && app->oidc.issuer && app->oidc.issuer[0] != '\0') {
        count++;
    }
    if (cfg->AcceptOidcRp) {
        size_t i;

        for (i = 0; i < app->oidc_rp.provider_count; i++) {
            const char *issuer = app->oidc_rp.providers[i].issuer;
            if (issuer && issuer[0] != '\0') {
                count++;
            }
        }
    }
    return count;
}

void mcp_prm_warn_if_no_authorization_server(const MCPConfig *cfg, const AppConfig *app) {
    if (!cfg || (!cfg->AcceptOidcIdP && !cfg->AcceptOidcRp)) {
        return;
    }
    if (mcp_prm_authorization_server_count(cfg, app) == 0) {
        log_this(SR_MCP,
                 "MCP authorization_servers would be empty while OIDC acceptance is enabled",
                 LOG_LEVEL_ALERT, 0);
    }
}
