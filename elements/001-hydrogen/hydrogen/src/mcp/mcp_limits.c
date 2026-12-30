/*
 * Per-pod MCP connection rate and concurrency limits.
 * Slots are process-local. Another pod has its own table.
 */

#include <src/hydrogen.h>

#include <src/mcp/mcp_limits.h>

#include <pthread.h>
#include <string.h>
#include <time.h>

#define MCP_LIMIT_SLOTS 128

typedef struct McpLimitSlot {
    bool used;
    int user_id;
    char kind[16];
    char *client;
    int in_flight;
    double tokens;
    long long last_ms;
} McpLimitSlot;

static McpLimitSlot mcp_limit_slots[MCP_LIMIT_SLOTS];
static pthread_mutex_t mcp_limit_lock = PTHREAD_MUTEX_INITIALIZER;

const char *mcp_limit_kind(const McpAuthResult *auth) {
    if (!auth) {
        return "none";
    }
    if (auth->is_pat) {
        return "pat";
    }
    if (auth->kind == MCP_AUTH_KIND_OIDC_IDP) {
        return "oidc_idp";
    }
    if (auth->kind == MCP_AUTH_KIND_OIDC_RP) {
        return "oidc_rp";
    }
    if (auth->kind == MCP_AUTH_KIND_HYDROGEN_JWT) {
        return "hydrogen_jwt";
    }
    return "none";
}

long long mcp_limit_now_ms(void) {
    struct timespec ts;

    if (clock_gettime(CLOCK_MONOTONIC, &ts) != 0) {
        return 0;
    }
    return ((long long)ts.tv_sec * 1000LL) + ((long long)ts.tv_nsec / 1000000LL);
}

void mcp_limit_reset(void) {
    int i;

    pthread_mutex_lock(&mcp_limit_lock);
    for (i = 0; i < MCP_LIMIT_SLOTS; i++) {
        free(mcp_limit_slots[i].client);
        mcp_limit_slots[i].client = NULL;
    }
    memset(mcp_limit_slots, 0, sizeof(mcp_limit_slots));
    pthread_mutex_unlock(&mcp_limit_lock);
}

int mcp_limit_slot(int user_id, const char *kind, const char *client, bool create) {
    int free_slot = -1;
    int i;
    const char *use_kind = kind ? kind : "";
    const char *use_client = client ? client : "";

    for (i = 0; i < MCP_LIMIT_SLOTS; i++) {
        McpLimitSlot *slot = &mcp_limit_slots[i];

        if (!slot->used) {
            if (free_slot < 0) {
                free_slot = i;
            }
            continue;
        }
        if (slot->user_id == user_id && strcmp(slot->kind, use_kind) == 0 &&
            strcmp(slot->client ? slot->client : "", use_client) == 0) {
            return i;
        }
    }
    if (!create || free_slot < 0) {
        return -1;
    }

    mcp_limit_slots[free_slot].used = true;
    mcp_limit_slots[free_slot].user_id = user_id;
    snprintf(mcp_limit_slots[free_slot].kind, sizeof(mcp_limit_slots[free_slot].kind),
             "%s", use_kind);
    mcp_limit_slots[free_slot].client = strdup(use_client);
    if (!mcp_limit_slots[free_slot].client) {
        mcp_limit_slots[free_slot].used = false;
        return -1;
    }
    mcp_limit_slots[free_slot].in_flight = 0;
    mcp_limit_slots[free_slot].tokens = 0;
    mcp_limit_slots[free_slot].last_ms = 0;
    return free_slot;
}

bool mcp_limit_applies(const MCPConfig *cfg, const McpAuthResult *auth) {
    if (!cfg || !auth || auth->user_id <= 0) {
        return false;
    }
    if (cfg->ConnectionMaxInFlight <= 0 && cfg->ConnectionRatePerMinute <= 0) {
        return false;
    }
    if (auth->is_pat) {
        return true;
    }
    if (auth->kind == MCP_AUTH_KIND_OIDC_IDP || auth->kind == MCP_AUTH_KIND_OIDC_RP) {
        return true;
    }
    if (auth->kind == MCP_AUTH_KIND_HYDROGEN_JWT && cfg->ConnectionPolicyAppliesToHydrogenJWT) {
        return true;
    }
    return false;
}

bool mcp_limit_reserve(const MCPConfig *cfg, McpAuthResult *auth,
                       int *retry_after, const char **reason_out) {
    const char *client_key;
    int index;
    int capacity;
    int rate;
    int max_in_flight;
    McpLimitSlot *slot;

    if (retry_after) {
        *retry_after = 0;
    }
    if (reason_out) {
        *reason_out = NULL;
    }
    if (!mcp_limit_applies(cfg, auth)) {
        return true;
    }

    client_key = "";
    if (!cfg->ConnectionLimitScope || strcmp(cfg->ConnectionLimitScope, "account") != 0) {
        client_key = auth->client_id ? auth->client_id : "";
    }
    max_in_flight = cfg->ConnectionMaxInFlight;
    rate = cfg->ConnectionRatePerMinute;
    capacity = cfg->ConnectionRateBurst > 0 ? cfg->ConnectionRateBurst : rate;

    pthread_mutex_lock(&mcp_limit_lock);
    index = mcp_limit_slot(auth->user_id, mcp_limit_kind(auth), client_key, true);
    if (index < 0) {
        pthread_mutex_unlock(&mcp_limit_lock);
        if (retry_after) {
            *retry_after = 1;
        }
        if (reason_out) {
            *reason_out = "concurrency";
        }
        return false;
    }
    slot = &mcp_limit_slots[index];
    if (max_in_flight > 0 && slot->in_flight >= max_in_flight) {
        pthread_mutex_unlock(&mcp_limit_lock);
        if (retry_after) {
            *retry_after = 1;
        }
        if (reason_out) {
            *reason_out = "concurrency";
        }
        return false;
    }
    if (rate > 0) {
        long long now = mcp_limit_now_ms();
        if (slot->last_ms == 0) {
            slot->tokens = (double)capacity;
            slot->last_ms = now > 0 ? now : 1;
        } else if (now > slot->last_ms) {
            slot->tokens += ((double)(now - slot->last_ms) * (double)rate) / 60000.0;
            if (slot->tokens > (double)capacity) {
                slot->tokens = (double)capacity;
            }
            slot->last_ms = now;
        }
        if (slot->tokens < 1.0) {
            double deficit = 1.0 - slot->tokens;
            double seconds_d = (deficit * 60.0) / (double)rate;
            int seconds = (int)seconds_d;

            if ((double)seconds < seconds_d) {
                seconds++;
            }
            if (seconds < 1) {
                seconds = 1;
            }
            pthread_mutex_unlock(&mcp_limit_lock);
            if (retry_after) {
                *retry_after = seconds;
            }
            if (reason_out) {
                *reason_out = "rate";
            }
            return false;
        }
        slot->tokens -= 1.0;
    }
    if (max_in_flight > 0) {
        slot->in_flight++;
    }
    auth->limit_held = true;
    pthread_mutex_unlock(&mcp_limit_lock);
    return true;
}

void mcp_limit_release(McpAuthResult *auth) {
    const char *client_key = "";
    int index;

    if (!auth || !auth->limit_held) {
        return;
    }
    if (app_config && app_config->mcp.ConnectionLimitScope &&
        strcmp(app_config->mcp.ConnectionLimitScope, "account") == 0) {
        client_key = "";
    } else if (auth->client_id) {
        client_key = auth->client_id;
    }
    pthread_mutex_lock(&mcp_limit_lock);
    index = mcp_limit_slot(auth->user_id, mcp_limit_kind(auth), client_key, false);
    if (index >= 0 && mcp_limit_slots[index].in_flight > 0) {
        mcp_limit_slots[index].in_flight--;
    }
    pthread_mutex_unlock(&mcp_limit_lock);
    auth->limit_held = false;
}

char *mcp_limit_rate_body(const char *reason, int retry_after) {
    json_t *root = json_object();
    char *out;

    if (!root) {
        return NULL;
    }
    if (!reason || reason[0] == '\0') {
        reason = "rate";
    }
    if (retry_after < 1) {
        retry_after = 1;
    }
    json_object_set_new(root, "error", json_string("rate_limited"));
    json_object_set_new(root, "reason", json_string(reason));
    json_object_set_new(root, "retry_after", json_integer(retry_after));
    out = json_dumps(root, JSON_COMPACT);
    json_decref(root);
    return out;
}
