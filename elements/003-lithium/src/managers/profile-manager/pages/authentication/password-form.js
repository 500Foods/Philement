/**
 * Pure helpers for the Authentication page.
 * The browser never hashes a password and never sends a hash.
 */

export const PASSWORD_MIN = 8;
export const PASSWORD_MAX = 128;

const HINT = {
  incomplete: '8 to 128 characters.',
  length: 'Password must be 8 to 128 characters.',
  mismatch: 'The new passwords do not match.',
  unchanged: 'Choose a different password.',
  ok: '8 to 128 characters.',
};

/** This session from the JWT. A provider id means an IdP sign-in. */
export function sessionFromClaims(claims) {
  const raw = typeof claims?.idp_provider === 'string' ? claims.idp_provider.trim() : '';
  const iat = Number(claims?.iat);
  return {
    provider: raw || null,
    iat: Number.isFinite(iat) && iat > 0 ? iat : 0,
  };
}

/** Display clock for the original sign-in. format receives an ISO string. */
export function sessionSignedInText(iat, format) {
  const n = Number(iat);
  if (!Number.isFinite(n) || n <= 0 || typeof format !== 'function') return '-';
  return format(new Date(n * 1000).toISOString());
}

/** Password, or the provider label from GET /api/auth/oidc/account. */
export function methodLabel(session, account) {
  if (!session?.provider) return 'Password';
  const label = typeof account?.label === 'string' ? account.label.trim() : '';
  return label || session.provider;
}

/** https or http account-console URL, or null. */
export function accountPasswordLink(account) {
  const url = typeof account?.url === 'string' ? account.url.trim() : '';
  if (!/^https?:\/\//i.test(url)) return null;
  return url;
}

/**
 * Whether Change password can be sent.
 * @returns {{ ok: boolean, reason: string, hint: string }}
 */
export function passwordChangeState(fields) {
  const current = String(fields?.current ?? '');
  const next = String(fields?.next ?? '');
  const confirm = String(fields?.confirm ?? '');
  if (!current || !next || !confirm) {
    return { ok: false, reason: 'incomplete', hint: HINT.incomplete };
  }
  if (next.length < PASSWORD_MIN || next.length > PASSWORD_MAX) {
    return { ok: false, reason: 'length', hint: HINT.length };
  }
  if (next !== confirm) {
    return { ok: false, reason: 'mismatch', hint: HINT.mismatch };
  }
  if (next === current) {
    return { ok: false, reason: 'unchanged', hint: HINT.unchanged };
  }
  return { ok: true, reason: 'ok', hint: HINT.ok };
}

/** POST /api/auth/password body. No hash field. */
export function passwordChangeBody(fields) {
  return {
    current_password: String(fields?.current ?? ''),
    new_password: String(fields?.next ?? ''),
  };
}
