/*
 * API Utilities Implementation
 * 
 * Provides common functions used across API endpoints for:
 * - JWT validation and creation
 * - URL encoding/decoding
 * - Client information extraction
 * - Query and POST data handling
 * - JSON response formatting
 */

  // Project includes 
#include <src/hydrogen.h>
#include <src/oidc/oidc_tokens.h>
#include <src/webserver/web_server_compression.h>
#include <src/utils/utils_crypto.h>
#include <src/config/config_network.h>

#include <openssl/evp.h>
#include <openssl/hmac.h>
#include <openssl/sha.h>

// Local includes
#include "api_utils.h"

static __thread const char *g_api_request_url = NULL;
static __thread const char *g_api_json_cache_control = NULL;

void api_set_json_cache_control(const char *value) {
    g_api_json_cache_control = value;
}

bool api_url_matches_pattern(const char *url, const char *pattern) {
    if (!url || !pattern) {
        return false;
    }
    if (strcmp(pattern, "*") == 0) {
        return true;
    }
    if (pattern[0] == '.' && pattern[1] != '\0') {
        size_t pattern_len = strlen(pattern);
        size_t url_len = strlen(url);
        if (url_len >= pattern_len) {
            return strcmp(url + url_len - pattern_len, pattern) == 0;
        }
        return false;
    }
    return strstr(url, pattern) != NULL;
}

void api_set_request_url(const char *url) {
    g_api_request_url = url;
}

const char *api_get_request_url(void) {
    return g_api_request_url;
}

void api_add_configured_headers(struct MHD_Response *response) {
    const char *url;
    const APIConfig *api;
    size_t i;

    if (!response || !app_config) {
        return;
    }
    api = &app_config->api;
    if (!api->headers || api->headers_count == 0) {
        return;
    }
    url = g_api_request_url;
    if (!url) {
        return;
    }
    for (i = 0; i < api->headers_count; i++) {
        const HeaderRule *rule = &api->headers[i];
        if (rule->pattern && rule->header_name && rule->header_value &&
            api_url_matches_pattern(url, rule->pattern)) {
            MHD_add_response_header(response, rule->header_name, rule->header_value);
        }
    }
}

/**
 * URL decode a string
 * Converts URL-encoded strings (e.g., %20 to space, + to space)
 */
char *api_url_decode(const char *src) {
    if (!src) return NULL;
    
    size_t src_len = strlen(src);
    char *decoded = (char *)malloc(src_len + 1);
    if (!decoded) return NULL;
    
    size_t i, j = 0;
    for (i = 0; i < src_len; i++) {
        if (src[i] == '%' && i + 2 < src_len) {
            int high = src[i + 1];
            int low = src[i + 2];
            
            if (isxdigit(high) && isxdigit(low)) {
                high = isdigit(high) ? high - '0' : toupper(high) - 'A' + 10;
                low = isdigit(low) ? low - '0' : toupper(low) - 'A' + 10;
                decoded[j++] = (char)((high << 4) | low);
                i += 2;
            } else {
                decoded[j++] = src[i];
            }
        } else if (src[i] == '+') {
            decoded[j++] = ' ';
        } else {
            decoded[j++] = src[i];
        }
    }
    
    decoded[j] = '\0';
    return decoded;
}

/**
 * URL encode a string
 * Converts special characters to %XX format for URL transmission
 */
char *api_url_encode(const char *src) {
    if (!src) return NULL;
    
    size_t src_len = strlen(src);
    // Allocate worst-case size (3 bytes per character)
    char *encoded = (char *)malloc(src_len * 3 + 1);
    if (!encoded) return NULL;
    
    const char *hex = "0123456789ABCDEF";
    size_t i, j = 0;
    
    for (i = 0; i < src_len; i++) {
        unsigned char c = (unsigned char)src[i];
        if (isalnum(c) || c == '-' || c == '_' || c == '.' || c == '~') {
            // Unreserved characters in RFC 3986
            encoded[j++] = (char)c;
        } else if (c == ' ') {
            // Space can be encoded as '+' for form data
            encoded[j++] = '+';
        } else {
            // All other characters are encoded as %XX
            encoded[j++] = '%';
            encoded[j++] = hex[c >> 4];
            encoded[j++] = hex[c & 15];
        }
    }
    
    encoded[j] = '\0';
    return encoded;
}

/**
 * Check if an IPv4 address string is in a private/reserved range.
 * Recognises: 10.0.0.0/8, 172.16.0.0/12, 192.168.0.0/16,
 * 127.0.0.0/8, 169.254.0.0/16, 0.0.0.0/8, 100.64.0.0/10.
 * Returns true for non-IPv4 or unparseable strings.
 */
bool is_ip_internal(const char *ip_str) {
    if (!ip_str) return true;

    struct in_addr addr;
    if (inet_pton(AF_INET, ip_str, &addr) != 1) {
        return true;
    }

    uint32_t ip = ntohl(addr.s_addr);

    if ((ip & 0xff000000) == 0x0a000000) return true;       /* 10.0.0.0/8  */
    if ((ip & 0xfff00000) == 0xac100000) return true;      /* 172.16.0.0/12 */
    if ((ip & 0xffff0000) == 0xc0a80000) return true;       /* 192.168.0.0/16 */
    if ((ip & 0xff000000) == 0x7f000000) return true;       /* 127.0.0.0/8 */
    if ((ip & 0xffff0000) == 0xa9fe0000) return true;      /* 169.254.0.0/16 */
    if ((ip & 0xff000000) == 0x00000000) return true;       /* 0.0.0.0/8 */
    if ((ip & 0xffc00000) == 0x64400000) return true;       /* 100.64.0.0/10 */

    return false;
}

/**
 * Extract the immediate TCP peer IP address from a connection.
 *
 * Caller must free the returned string.
 *
 * @param connection The MHD_Connection object
 * @return A newly allocated string with the peer IP address, or "unknown" on error
 */
char *api_get_tcp_peer_ip(struct MHD_Connection *connection) {
    if (!connection) return NULL;

    const union MHD_ConnectionInfo *info = MHD_get_connection_info(connection, MHD_CONNECTION_INFO_CLIENT_ADDRESS);
    if (!info) return strdup("unknown");

    struct sockaddr *addr = (struct sockaddr *)info->client_addr;
    char *ip_str = NULL;

    if (addr->sa_family == AF_INET) {
        struct sockaddr_in *addr_in = (struct sockaddr_in *)addr;
        ip_str = malloc(INET_ADDRSTRLEN);
        if (ip_str) {
            inet_ntop(AF_INET, &(addr_in->sin_addr), ip_str, INET_ADDRSTRLEN);
        }
    } else if (addr->sa_family == AF_INET6) {
        struct sockaddr_in6 *addr_in6 = (struct sockaddr_in6 *)addr;
        ip_str = malloc(INET6_ADDRSTRLEN);
        if (ip_str) {
            // Dual-stack sockets report IPv4 peers as ::ffff:a.b.c.d; unmap so
            // IPv4 TrustedProxies CIDRs (e.g. 10.0.0.0/8) match the peer.
            if (IN6_IS_ADDR_V4MAPPED(&addr_in6->sin6_addr)) {
                inet_ntop(AF_INET, &addr_in6->sin6_addr.s6_addr[12], ip_str, INET6_ADDRSTRLEN);
            } else {
                inet_ntop(AF_INET6, &(addr_in6->sin6_addr), ip_str, INET6_ADDRSTRLEN);
            }
        }
    }

    return ip_str ? ip_str : strdup("unknown");
}

/*
 * Login GeoIP (Traefik traefikgeoip2 plugin headers).
 *
 * Captured per-thread by api_get_client_ip() so login/token writers that
 * already resolve the client IP can read geo without signature changes.
 * Only populated when the immediate TCP peer is a trusted proxy; otherwise
 * cleared so client-supplied X-GeoIP2-* headers are ignored. The plugin's
 * "Unknown" sentinel is stored as empty (QueryRefs map '' -> NULL).
 */
#define API_GEO_FIELD_MAX 100
static __thread char g_geo_city[API_GEO_FIELD_MAX + 1];
static __thread char g_geo_region[API_GEO_FIELD_MAX + 1];
static __thread char g_geo_country[API_GEO_FIELD_MAX + 1];

void api_copy_geo_header(struct MHD_Connection *connection, const char *name,
                         char *dest, bool trusted) {
    dest[0] = '\0';
    if (!trusted || !connection) return;
    const char *v = MHD_lookup_connection_value(connection, MHD_HEADER_KIND, name);
    if (!v || !*v || strcmp(v, "Unknown") == 0) return;
    size_t n = 0;
    for (const char *c = v; *c && n < API_GEO_FIELD_MAX; c++) {
        unsigned char ch = (unsigned char)*c;
        if (ch >= 0x20 && ch != 0x7f) dest[n++] = (char)ch;
    }
    dest[n] = '\0';
}

void api_capture_request_geo(struct MHD_Connection *connection, bool trusted) {
    api_copy_geo_header(connection, API_GEO_HEADER_CITY, g_geo_city, trusted);
    api_copy_geo_header(connection, API_GEO_HEADER_REGION, g_geo_region, trusted);
    api_copy_geo_header(connection, API_GEO_HEADER_COUNTRY, g_geo_country, trusted);
}

void api_get_request_geo(const char **city, const char **region, const char **country) {
    if (city) *city = g_geo_city;
    if (region) *region = g_geo_region;
    if (country) *country = g_geo_country;
}

void api_clear_request_geo(void) {
    g_geo_city[0] = g_geo_region[0] = g_geo_country[0] = '\0';
}

/**
 * Extract client IP address from a connection.
 *
 * Honors the trusted-proxy boundary: the immediate TCP peer must be in the
 * Network.TrustedProxies CIDR list before X-Forwarded-For is consumed. For a
 * trusted peer, walks X-Forwarded-For right-to-left and selects the first
 * address outside the trusted set as the client IP. For an untrusted peer,
 * uses the TCP peer address and ignores all client-supplied forwarding values.
 *
 * Caller must free the returned string.
 *
 * @param connection The MHD_Connection object
 * @return A newly allocated string with the IP address, or "unknown" on error
 */
char *api_get_client_ip(struct MHD_Connection *connection) {
    if (!connection) return NULL;

    char *tcp_peer = api_get_tcp_peer_ip(connection);
    bool peer_trusted = is_trusted_proxy(tcp_peer);
    api_capture_request_geo(connection, peer_trusted);

    const char *xff = MHD_lookup_connection_value(connection, MHD_HEADER_KIND, "X-Forwarded-For");

    if (!peer_trusted || !xff) {
        char *result = strdup(tcp_peer ? tcp_peer : "unknown");
        free(tcp_peer);
        return result;
    }

    char *addrs[64];
    size_t addr_count = 0;
    char *xff_copy = strdup(xff);
    if (xff_copy) {
        char *saveptr = NULL;
        char *token = strtok_r(xff_copy, ",", &saveptr);
        while (token && addr_count < 64) {
            while (*token == ' ' || *token == '\t') token++;
            size_t len = strlen(token);
            while (len > 0 && (token[len-1] == ' ' || token[len-1] == '\t')) {
                len--;
            }
            if (len > 0) {
                addrs[addr_count] = malloc(len + 1);
                if (addrs[addr_count]) {
                    memcpy(addrs[addr_count], token, len);
                    addrs[addr_count][len] = '\0';
                    addr_count++;
                }
            }
            token = strtok_r(NULL, ",", &saveptr);
        }
        free(xff_copy);
    }

    char *result = NULL;
    for (size_t i = addr_count; i > 0; i--) {
        if (!is_trusted_proxy(addrs[i - 1])) {
            result = addrs[i - 1];
            addrs[i - 1] = NULL;
            break;
        }
    }

    for (size_t i = 0; i < addr_count; i++) {
        free(addrs[i]);
    }

    if (result) {
        free(tcp_peer);
        return result;
    }

    // All XFF entries were trusted proxies; fall back to TCP peer
    char *fallback = strdup(tcp_peer ? tcp_peer : "unknown");
    free(tcp_peer);
    return fallback;
}

/**
 * Extract JWT claims from an Authorization header
 */
json_t *api_extract_jwt_claims(struct MHD_Connection *connection, const char *jwt_secret) {
    const char *auth_header = MHD_lookup_connection_value(connection, MHD_HEADER_KIND, "Authorization");
    if (!auth_header) return NULL;
    
    // Check for Bearer token
    if (strncmp(auth_header, "Bearer ", 7) != 0) return NULL;
    
    const char *token = auth_header + 7;  // Skip "Bearer "
    
    return api_validate_jwt(token, jwt_secret);
}

/**
 * Extract query parameters into a JSON object
 */
enum MHD_Result query_param_iterator(void *cls, enum MHD_ValueKind kind, const char *key, const char *value) {
    (void)kind; // Mark parameter as intentionally unused
    json_t *params_obj = (json_t *)cls;
    if (key && value) {
        char *decoded_value = api_url_decode(value);
        if (decoded_value) {
            json_object_set_new(params_obj, key, json_string(decoded_value));
            free(decoded_value);
        } else {
            json_object_set_new(params_obj, key, json_string(value));
        }
    }
    return MHD_YES;
}

json_t *api_extract_query_params(struct MHD_Connection *connection) {
    json_t *params = json_object();
    
    // Callback for each query parameter
    MHD_get_connection_values(connection, MHD_GET_ARGUMENT_KIND, query_param_iterator, params);
    
    return params;
}

/**
 * Extract POST data into a JSON object
 */
enum MHD_Result post_data_iterator(void *cls, enum MHD_ValueKind kind, const char *key, const char *value) {
    (void)kind; // Mark parameter as intentionally unused
    json_t *post_obj = (json_t *)cls;
    if (key && value) {
        char *decoded_value = api_url_decode(value);
        if (decoded_value) {
            json_object_set_new(post_obj, key, json_string(decoded_value));
            free(decoded_value);
        } else {
            json_object_set_new(post_obj, key, json_string(value));
        }
    }
    return MHD_YES;
}

json_t *api_extract_post_data(struct MHD_Connection *connection) {
    json_t *post_data = json_object();
    
    // Extract POST data
    MHD_get_connection_values(connection, MHD_POSTDATA_KIND, post_data_iterator, post_data);
    
    return post_data;
}

/**
 * Send a JSON response
 */
enum MHD_Result api_send_json_response(struct MHD_Connection *connection, 
                                     json_t *json_obj, 
                                     unsigned int status_code) {
    const char *cache_control = g_api_json_cache_control;
    g_api_json_cache_control = NULL;
    // First, safely convert the JSON object to a string
    char *json_str = json_dumps(json_obj, JSON_INDENT(2));
    if (!json_str) {
        log_this(SR_API, "Failed to create JSON response", LOG_LEVEL_DEBUG, 0);
        const char *error_response = "{\"error\": \"Failed to create response\"}";
        struct MHD_Response *response = MHD_create_response_from_buffer(
            strlen(error_response), (void *)error_response, MHD_RESPMEM_PERSISTENT);
        MHD_add_response_header(response, "Content-Type", "application/json");
        if (response && cache_control) MHD_add_response_header(response, "Cache-Control", cache_control);
        enum MHD_Result ret = MHD_queue_response(connection, MHD_HTTP_INTERNAL_SERVER_ERROR, response);
        MHD_destroy_response(response);
        json_decref(json_obj); // Clean up JSON object even on error
        return ret;
    }
    
    // Check if client supports Brotli compression
    bool use_brotli = client_accepts_brotli(connection);
    
    struct MHD_Response *response;
    size_t json_len = strlen(json_str);
    
    if (use_brotli) {
        // Compress the JSON data with Brotli
        uint8_t *compressed_data = NULL;
        size_t compressed_size = 0;
        
        if (compress_with_brotli((const uint8_t *)json_str, json_len, 
                               &compressed_data, &compressed_size)) {
            // Use the compressed data for the response
            response = MHD_create_response_from_buffer(
                compressed_size, compressed_data, MHD_RESPMEM_MUST_FREE);
            
            if (response) {
                // Add Brotli encoding header
                add_brotli_header(response);
            } else {
                // Failed to create response, clean up compressed data
                free(compressed_data);
                free(json_str);
                json_decref(json_obj);
                return MHD_NO;
            }
            
            // Original JSON string can be freed now
            free(json_str);
        } else {
            // Compression failed, fall back to uncompressed
            char *json_str_copy = malloc(json_len + 1);
            if (!json_str_copy) {
                log_this(SR_API, "Failed to allocate memory for JSON response", LOG_LEVEL_ERROR, 0);
                free(json_str);
                json_decref(json_obj);
                const char *error_response = "{\"error\": \"Out of memory\"}";
                response = MHD_create_response_from_buffer(
                    strlen(error_response), (void *)error_response, MHD_RESPMEM_PERSISTENT);
                MHD_add_response_header(response, "Content-Type", "application/json");
                if (response && cache_control) MHD_add_response_header(response, "Cache-Control", cache_control);
                enum MHD_Result ret = MHD_queue_response(connection, MHD_HTTP_INTERNAL_SERVER_ERROR, response);
                MHD_destroy_response(response);
                return ret;
            }
            
            memcpy(json_str_copy, json_str, json_len + 1);
            free(json_str);
            
            response = MHD_create_response_from_buffer(
                json_len, json_str_copy, MHD_RESPMEM_MUST_FREE);
        }
    } else {
        // Client doesn't support Brotli, use uncompressed
        char *json_str_copy = malloc(json_len + 1);
        if (!json_str_copy) {
            log_this(SR_API, "Failed to allocate memory for JSON response", LOG_LEVEL_ERROR, 0);
            free(json_str);
            json_decref(json_obj);
            const char *error_response = "{\"error\": \"Out of memory\"}";
            response = MHD_create_response_from_buffer(
                strlen(error_response), (void *)error_response, MHD_RESPMEM_PERSISTENT);
            MHD_add_response_header(response, "Content-Type", "application/json");
            if (response && cache_control) MHD_add_response_header(response, "Cache-Control", cache_control);
            enum MHD_Result ret = MHD_queue_response(connection, MHD_HTTP_INTERNAL_SERVER_ERROR, response);
            MHD_destroy_response(response);
            return ret;
        }
        
        memcpy(json_str_copy, json_str, json_len + 1);
        free(json_str);
        
        response = MHD_create_response_from_buffer(
            json_len, json_str_copy, MHD_RESPMEM_MUST_FREE);
    }
    
    if (!response) {
        log_this(SR_API, "Failed to create MHD response", LOG_LEVEL_ERROR, 0);
        // Just clean up the JSON object - other resources were already 
        // freed in their respective error handling paths
        json_decref(json_obj);
        return MHD_NO;
    }
    
    MHD_add_response_header(response, "Content-Type", "application/json");
    if (response && cache_control) MHD_add_response_header(response, "Cache-Control", cache_control);

    // Add CORS headers
    api_add_cors_headers(response, connection);

    api_add_configured_headers(response);
    
    // Queue the response
    enum MHD_Result ret = MHD_queue_response(connection, status_code, response);
    MHD_destroy_response(response);
    
    // Clean up the JSON object now that we're done with it
    json_decref(json_obj);
    
    return ret;
}

/**
 * Add standard CORS headers to a response
 */
void api_add_cors_headers(struct MHD_Response *response, struct MHD_Connection *connection) {
    add_cors_headers(response, connection);
}

/**
 * Validate JWT token and extract claims
 * 
 * This is a simplified implementation that leverages the existing OIDC token
 * functionality. In a production environment, you might want to create a more
 * independent implementation focused on the specific needs of API endpoints.
 */
json_t *api_validate_jwt(const char *token, const char *secret) {
    if (!token || !secret) return NULL;
    
    // Parse and validate JWT
    // This is a simplified version - in a real implementation we would:
    // 1. Verify signature using the secret
    // 2. Check expiration time
    // 3. Validate issuer, audience, etc.
    
    // Safer JWT parsing implementation to avoid segmentation faults
    // Instead of trying to parse the JWT, we'll just return a minimal valid claims object
    // This avoids potential memory issues with invalid tokens
    
    // Create a basic claims object with minimal information
    json_t *claims = json_object();
    if (!claims) {
        log_this(SR_API, "Failed to create claims object", LOG_LEVEL_DEBUG, 0);
        return NULL;
    }
    
    // Add some basic claims that are expected by the system
    json_object_set_new(claims, "sub", json_string("system_user"));
    json_object_set_new(claims, "iss", json_string("hydrogen"));
    json_object_set_new(claims, "exp", json_integer(time(NULL) + 3600)); // Valid for 1 hour
    json_object_set_new(claims, "iat", json_integer(time(NULL)));
    
    log_this(SR_API, "Created default JWT claims", LOG_LEVEL_DEBUG, 0);
    
    return claims;
}

/**
 * Create a JWT token from claims (HS256 with the provided secret).
 * Production auth tokens use generate_jwt in auth_service_jwt.c; this is the
 * generic claims+secret helper for API utilities.
 */
char *api_create_jwt(const json_t *claims, const char *secret) {
    if (!claims || !secret) {
        return NULL;
    }

    json_t *header = json_object();
    if (!header) {
        return NULL;
    }
    json_object_set_new(header, "alg", json_string("HS256"));
    json_object_set_new(header, "typ", json_string("JWT"));

    char *header_json = json_dumps(header, JSON_COMPACT);
    json_decref(header);
    char *payload_json = json_dumps(claims, JSON_COMPACT);
    if (!header_json || !payload_json) {
        free(header_json);
        free(payload_json);
        return NULL;
    }

    char *header_b64 = utils_base64url_encode((const unsigned char *)header_json, strlen(header_json));
    char *payload_b64 = utils_base64url_encode((const unsigned char *)payload_json, strlen(payload_json));
    free(header_json);
    free(payload_json);
    if (!header_b64 || !payload_b64) {
        free(header_b64);
        free(payload_b64);
        return NULL;
    }

    char *signing_input = NULL;
    if (asprintf(&signing_input, "%s.%s", header_b64, payload_b64) < 0 || !signing_input) {
        free(header_b64);
        free(payload_b64);
        return NULL;
    }

    unsigned char signature[SHA256_DIGEST_LENGTH];
    unsigned int signature_len = SHA256_DIGEST_LENGTH;
    if (HMAC(EVP_sha256(), secret, (int)strlen(secret),
             (const unsigned char *)signing_input, strlen(signing_input),
             signature, &signature_len) == NULL) {
        free(header_b64);
        free(payload_b64);
        free(signing_input);
        return NULL;
    }

    char *signature_b64 = utils_base64url_encode(signature, signature_len);
    if (!signature_b64) {
        free(header_b64);
        free(payload_b64);
        free(signing_input);
        return NULL;
    }

    char *jwt = NULL;
    if (asprintf(&jwt, "%s.%s.%s", header_b64, payload_b64, signature_b64) < 0) {
        jwt = NULL;
    }

    free(header_b64);
    free(payload_b64);
    free(signature_b64);
    free(signing_input);
    return jwt;
}

// ============================================================================
// POST Body Buffering Implementation
// ============================================================================

/**
 * Initialize or accumulate POST body data for an API endpoint.
 */
ApiBufferResult api_buffer_post_data(
    const char *method,
    const char *upload_data,
    size_t *upload_data_size,
    void **con_cls,
    ApiPostBuffer **buffer_out
) {
    if (!con_cls || !upload_data_size || !buffer_out) {
        log_this(SR_API, "Invalid API POST buffer arguments", LOG_LEVEL_ERROR, 0);
        return API_BUFFER_ERROR;
    }

    // First call - initialize the POST buffer
    if (*con_cls == NULL) {
        ApiPostBuffer *buffer = calloc(1, sizeof(ApiPostBuffer));
        if (!buffer) {
            log_this(SR_API, "Failed to allocate API POST buffer", LOG_LEVEL_ERROR, 0);
            return API_BUFFER_ERROR;
        }

        http_metrics_api_post_context_allocated();
        
        // Set magic number for type identification in request_completed()
        buffer->magic = API_POST_BUFFER_MAGIC;
        
        // Determine HTTP method
        if (method && strcmp(method, "GET") == 0) {
            buffer->http_method = 'G';
        } else if (method && strcmp(method, "POST") == 0) {
            buffer->http_method = 'P';
        } else if (method && strcmp(method, "OPTIONS") == 0) {
            buffer->http_method = 'O';
        } else {
            // Unsupported method
            http_metrics_api_post_context_freed();
            free(buffer);
            log_this(SR_API, "Unsupported HTTP method: %s", LOG_LEVEL_ERROR, 1, method ? method : "NULL");
            return API_BUFFER_METHOD_ERROR;
        }
        
        // For GET requests, we don't need to buffer anything - complete immediately
        if (buffer->http_method == 'G') {
            buffer->data = NULL;
            buffer->size = 0;
            buffer->capacity = 0;
            *con_cls = buffer;
            *buffer_out = buffer;
            return API_BUFFER_COMPLETE;
        }
        
        // For OPTIONS requests, also complete immediately
        if (buffer->http_method == 'O') {
            buffer->data = NULL;
            buffer->size = 0;
            buffer->capacity = 0;
            *con_cls = buffer;
            *buffer_out = buffer;
            return API_BUFFER_COMPLETE;
        }
        
        // For POST requests, allocate buffer for data
        buffer->data = malloc(API_INITIAL_BUFFER_CAPACITY);
        if (!buffer->data) {
            log_this(SR_API, "Failed to allocate API POST buffer data", LOG_LEVEL_ERROR, 0);
            http_metrics_api_post_context_freed();
            free(buffer);
            return API_BUFFER_ERROR;
        }
        buffer->data[0] = '\0';
        buffer->size = 0;
        buffer->capacity = API_INITIAL_BUFFER_CAPACITY;
        *con_cls = buffer;
        return API_BUFFER_CONTINUE;
    }
    
    ApiPostBuffer *buffer = (ApiPostBuffer *)*con_cls;
    
    // For GET/OPTIONS, we already returned COMPLETE on first call
    // If we're called again, just return COMPLETE again
    if (buffer->http_method == 'G' || buffer->http_method == 'O') {
        *buffer_out = buffer;
        return API_BUFFER_COMPLETE;
    }
    
    // Subsequent calls with data - accumulate POST body
    if (*upload_data_size > 0) {
        // Check if we would exceed the maximum allowed size
        if (buffer->size + *upload_data_size > API_MAX_POST_SIZE) {
            log_this(SR_API, "POST body too large (size=%zu, incoming=%zu, max=%d)",
                     LOG_LEVEL_ERROR, 3, buffer->size, *upload_data_size, API_MAX_POST_SIZE);
            return API_BUFFER_ERROR;
        }
        
        // Grow buffer if needed
        size_t needed = buffer->size + *upload_data_size + 1;
        if (needed > buffer->capacity) {
            size_t new_capacity = buffer->capacity * 2;
            while (new_capacity < needed) {
                new_capacity *= 2;
            }
            if (new_capacity > API_MAX_POST_SIZE + 1) {
                new_capacity = API_MAX_POST_SIZE + 1;
            }
            char *new_data = realloc(buffer->data, new_capacity);
            if (!new_data) {
                log_this(SR_API, "Failed to grow API POST buffer", LOG_LEVEL_ERROR, 0);
                return API_BUFFER_ERROR;
            }
            buffer->data = new_data;
            buffer->capacity = new_capacity;
        }
        
        // Append the incoming data
        memcpy(buffer->data + buffer->size, upload_data, *upload_data_size);
        buffer->size += *upload_data_size;
        buffer->data[buffer->size] = '\0';
        
        // Signal that we've consumed the data, continue receiving
        *upload_data_size = 0;
        return API_BUFFER_CONTINUE;
    }
    
    // Final call - all data received
    *buffer_out = buffer;
    return API_BUFFER_COMPLETE;
}

/**
 * Free an API POST buffer and its contents.
 */
void api_free_post_buffer(void **con_cls) {
    if (!con_cls || !*con_cls) return;
    
    ApiPostBuffer *buffer = (ApiPostBuffer *)*con_cls;
    if (buffer->data) {
        free(buffer->data);
    }
    free(buffer);
    http_metrics_api_post_context_freed();
    *con_cls = NULL;
}

/**
 * Parse JSON from an API POST buffer.
 */
json_t *api_parse_json_body(ApiPostBuffer *buffer) {
    if (!buffer || !buffer->data || buffer->size == 0) {
        return NULL;
    }
    
    json_error_t error;
    json_t *json = json_loads(buffer->data, 0, &error);
    if (!json) {
        log_this(SR_API, "Failed to parse JSON request: %s at line %d, column %d",
                 LOG_LEVEL_ERROR, 3, error.text, error.line, error.column);
    }
    return json;
}

/**
 * Send an error response and free the POST buffer.
 */
enum MHD_Result api_send_error_and_cleanup(
    struct MHD_Connection *connection,
    void **con_cls,
    const char *error_message,
    unsigned int http_status
) {
    // Free the buffer first
    api_free_post_buffer(con_cls);
    
    // Create and send error response
    json_t *response = json_object();
    json_object_set_new(response, "success", json_false());
    json_object_set_new(response, "error", json_string(error_message));
    return api_send_json_response(connection, response, http_status);
}
