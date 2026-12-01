/*
 * Auth password change and the IdP account-console link.
 *
 * POST /api/auth/password changes the Lithium password for the signed-in
 * account. GET /api/auth/oidc/account returns the Keycloak signing-in page
 * built from the provider issuer when this session came from an IdP.
 */

#ifndef HYDROGEN_AUTH_PASSWORD_H
#define HYDROGEN_AUTH_PASSWORD_H

#include <microhttpd.h>
#include <stdbool.h>
#include <stddef.h>

#include <src/api/auth/auth_service.h>

//@ swagger:path /api/auth/password
//@ swagger:method POST
//@ swagger:operationId authChangePassword
//@ swagger:tags "Auth Service"
//@ swagger:summary Change the signed-in account's Lithium password
//@ swagger:description Verifies the current password, hashes the new one, and stores it. The account id comes from the JWT.

/**
 * Why a password change cannot proceed, or NULL when the pair is acceptable.
 * current_password may be shorter than the new-password minimum.
 * new_password must be 8 to 128 characters and must differ.
 */
const char *password_change_reject(const char *current_password, const char *new_password);

/** Sentence for a password_change_reject code. Unknown codes use the length rule. */
const char *password_change_message(const char *code);

/**
 * Keycloak Account Console signing-in page for an issuer.
 * The caller frees the result. NULL when the issuer is missing or not http(s).
 */
char *oidc_account_password_url(const char *issuer);

enum MHD_Result handle_post_auth_password(
    struct MHD_Connection *connection,
    const char *url,
    const char *method,
    const char *version,
    const char *upload_data,
    size_t *upload_data_size,
    void **con_cls
);

enum MHD_Result handle_get_auth_oidc_account(
    struct MHD_Connection *connection,
    const char *url,
    const char *method,
    const char *version,
    const char *upload_data,
    size_t *upload_data_size,
    void **con_cls
);

/** JSON `{ "error", "message" }`. The caller owns the object. */
json_t *password_error_body(const char *code, const char *message);

/** Release the parsed body and the JWT result. Either pointer may be NULL. */
void password_release(jwt_validation_result_t *jwt_result, json_t *request);

/**
 * Send a JSON body and release the request state.
 * api_send_json_response takes ownership of body.
 */
enum MHD_Result password_send(struct MHD_Connection *connection, jwt_validation_result_t *jwt_result,
                              json_t *request, json_t *body, unsigned int status);

#endif
