/**
 * Checks for the Tokens page. The server still refuses a role the account
 * does not hold, a bad name, and a lifetime other than 1d, 30d, or 1y.
 */

const LIFETIMES = new Set(['1d', '30d', '1y']);
const NAME_CHARS = /^[A-Za-z0-9._ -]+$/;

export function tokenNameOk(name) {
  if (typeof name !== 'string' || name.length < 1 || name.length > 64) return false;
  if (name.startsWith(' ') || name.endsWith(' ')) return false;
  if (!NAME_CHARS.test(name)) return false;
  return /[A-Za-z0-9._-]/.test(name);
}

export function tokenIssueState({ name, lifetime, roleIds, activeCount = 0 } = {}) {
  if (Number(activeCount) >= 20) {
    return { ok: false, hint: 'An account can hold 20 active tokens.' };
  }
  if (!tokenNameOk(name)) {
    return { ok: false, hint: 'Name is 1 to 64 letters, digits, spaces, or ._-.' };
  }
  if (!LIFETIMES.has(lifetime)) {
    return { ok: false, hint: 'Choose 1 day, 30 days, or 1 year.' };
  }
  const roles = Array.isArray(roleIds) ? roleIds : [];
  if (roles.length === 0 || roles.some((id) => !Number.isInteger(id) || id <= 0)) {
    return { ok: false, hint: 'Choose at least one role this account holds.' };
  }
  return {
    ok: true,
    hint: 'The secret is shown once. Later use keeps only roles the account still holds.',
  };
}

export function tokenIssueBody({ name, lifetime, roleIds }) {
  return {
    name,
    lifetime,
    roles: [...roleIds].sort((a, b) => a - b),
  };
}

export function roleLabels(csv, catalog) {
  const names = new Map((catalog || []).map((role) => [String(role.id), role.name]));
  return String(csv || '')
    .split(',')
    .map((part) => part.trim())
    .filter(Boolean)
    .map((id) => names.get(id) || id)
    .join(', ');
}

export function tokenErrorMessage(error, fallback) {
  const message = error?.data?.message;
  return typeof message === 'string' && message ? message : fallback;
}
