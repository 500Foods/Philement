/**
 * OIDC Client - OpenID Connect helper for Lithium
 *
 * Pure ES6 module. No DOM access. Fully unit-testable.
 *
 * Provides two entry points:
 *   startOidc(provider, returnTo, deps)   — redirect the browser to the OIDC
 *                                           /start endpoint for the given provider.
 *   exchangeHandoff(handoff, deps)        — POST the one-time handoff code to
 *                                           /api/auth/oidc/handoff and return the
 *                                           Hydrogen JWT envelope.
 *
 * Both functions accept an optional `deps` object for dependency injection
 * during tests:
 *   deps.getConfigValue  — override getConfigValue (default: real config)
 *   deps.window          — override window (default: globalThis.window)
 *   deps.fetch           — override fetch (default: globalThis.fetch)
 *
 * Error shapes thrown by exchangeHandoff:
 *   { message, code: "handoff_invalid" }   on 401
 *   { message, code: "server_error" }      on other non-2xx
 *   { message, code: "network" }           on network / fetch failure
 */

import { getConfigValue as _getConfigValue } from './config.js';
import { log, Subsystems, Status } from './log.js';

// ---------------------------------------------------------------------------
// startOidc
// ---------------------------------------------------------------------------

/**
 * Redirect the browser to the OIDC authorization start endpoint.
 *
 * Builds:
 *   <server.url>/api/auth/oidc/start?database=<db>&return_to=<returnTo>
 *
 * This is a full top-level navigation (window.location.href assignment) so
 * that the browser follows the server's 302 redirect to Keycloak naturally.
 * An XHR/fetch cannot follow a cross-origin redirect.
 *
 * @param {string} providerId - Provider id matching an entry in
 *   auth.oidc_providers[*].id (e.g. "500passwords").
 * @param {string|null} returnTo - Optional relative path to deep-link to after
 *   sign-in. Must start with "/". Not validated here — the server validates it.
 * @param {Object} [deps] - Dependency injection for tests.
 * @param {Function} [deps.getConfigValue] - Config accessor.
 * @param {Object}   [deps.window]         - Window substitute.
 * @throws {Error} If the provider id is not found in config.
 */
export function startOidc(providerId, returnTo = null, deps = {}) {
  const gcv = deps.getConfigValue ?? _getConfigValue;
  const win = deps.window ?? (typeof window !== 'undefined' ? window : null);

  if (!providerId || typeof providerId !== 'string') {
    throw new Error('startOidc: providerId is required');
  }

  // Locate the provider entry in config.
  const providers = gcv('auth.oidc_providers', []);
  const provider = Array.isArray(providers)
    ? providers.find(p => p && p.id === providerId)
    : null;

  if (!provider) {
    throw new Error(`startOidc: unknown provider "${providerId}"`);
  }

  // Build the start URL.
  const serverUrl = gcv('server.url', '');
  const startPath = provider.start_url ?? '/api/auth/oidc/start';
  const database = gcv('auth.default_database', '');

  const url = new URL(startPath, serverUrl || undefined);

  if (database) {
    url.searchParams.set('database', database);
  }

  // Named provider for Hydrogen multi-provider dispatch (OIDC_RP.Providers[].Name).
  // Matches Lithium config auth.oidc_providers[*].id.
  url.searchParams.set('provider', providerId);

  if (returnTo && typeof returnTo === 'string' && returnTo.startsWith('/')) {
    url.searchParams.set('return_to', returnTo);
  }
  if (deps.prompt === 'none') {
    url.searchParams.set('prompt', 'none');
  }

  const target = url.toString();

  log(Subsystems.AUTH, Status.INFO, `OIDC start: navigating to provider "${providerId}"`);

  if (win) {
    win.location.href = target;
  }

  return target;
}

// ---------------------------------------------------------------------------
// exchangeHandoff
// ---------------------------------------------------------------------------

/**
 * Exchange a one-time handoff code for a Hydrogen JWT.
 *
 * POSTs { "handoff": "<code>" } to /api/auth/oidc/handoff.
 * Returns the parsed response envelope on success:
 *   { token, expires_at, user_id, username, roles, success }
 *
 * Throws a structured Error on every failure:
 *   error.code = "handoff_invalid"  — 401 from the server
 *   error.code = "server_error"     — other non-2xx response
 *   error.code = "network"          — network / fetch failure
 *
 * The fetch uses credentials: "omit" (no cookies) and Cache-Control: no-store,
 * consistent with the Hydrogen /handoff security requirements.
 *
 * @param {string} handoff - The one-time handoff code from the URL parameter.
 * @param {Object} [deps]  - Dependency injection for tests.
 * @param {Function} [deps.getConfigValue] - Config accessor.
 * @param {Function} [deps.fetch]          - Fetch substitute.
 * @returns {Promise<Object>} Parsed response envelope.
 * @throws {Error} With a `.code` property describing the failure mode.
 */
export async function exchangeHandoff(handoff, deps = {}) {
  const gcv = deps.getConfigValue ?? _getConfigValue;
  const fetchFn = deps.fetch ?? (typeof fetch !== 'undefined' ? fetch : null);

  if (!handoff || typeof handoff !== 'string') {
    const err = new Error('exchangeHandoff: handoff code is required');
    err.code = 'network';
    throw err;
  }

  if (!fetchFn) {
    const err = new Error('exchangeHandoff: fetch is not available');
    err.code = 'network';
    throw err;
  }

  const serverUrl = gcv('server.url', '');
  const url = `${serverUrl}/api/auth/oidc/handoff`;

  log(Subsystems.AUTH, Status.INFO, 'OIDC handoff: exchanging handoff code');

  let response;
  try {
    response = await fetchFn(url, {
      method: 'POST',
      headers: {
        'Content-Type': 'application/json',
        'Accept': 'application/json',
        'Cache-Control': 'no-store',
      },
      credentials: 'omit',
      body: JSON.stringify({ handoff }),
    });
  } catch (fetchErr) {
    const err = new Error(`OIDC handoff exchange failed: ${fetchErr.message}`);
    err.code = 'network';
    err.cause = fetchErr;
    log(Subsystems.AUTH, Status.ERROR, `OIDC handoff: network error — ${fetchErr.message}`);
    throw err;
  }

  // Attempt to parse the response body regardless of status code.
  let data = null;
  try {
    const contentType = response.headers.get('content-type') ?? '';
    if (contentType.includes('application/json')) {
      data = await response.json();
    }
  } catch (_parseErr) {
    // Best-effort parse; a missing body is fine for error cases.
  }

  if (!response.ok) {
    const serverMessage = data?.error ?? data?.message ?? `HTTP ${response.status}`;
    const err = new Error(`OIDC handoff invalid: ${serverMessage}`);
    err.code = response.status === 401 ? 'handoff_invalid' : 'server_error';
    err.status = response.status;
    err.data = data;
    log(Subsystems.AUTH, Status.WARN,
      `OIDC handoff: server returned ${response.status} (${err.code})`);
    throw err;
  }

  log(Subsystems.AUTH, Status.SUCCESS,
    `OIDC handoff: exchange successful, user_id=${data?.user_id ?? 'unknown'}`);

  return data;
}

// ---------------------------------------------------------------------------
// Default export (convenience object, mirrors other core modules)
// ---------------------------------------------------------------------------

export default {
  startOidc,
  exchangeHandoff,
};
