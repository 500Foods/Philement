/**
 * OIDC Client Unit Tests
 *
 * Tests for startOidc() and exchangeHandoff() in src/core/oidc-client.js.
 *
 * All tests use dependency injection (deps object) to avoid touching the real
 * config, window, or fetch.
 */

import { describe, it, expect, vi, beforeEach } from 'vitest';
import { startOidc, exchangeHandoff } from '../../../src/core/oidc-client.js';

// ---------------------------------------------------------------------------
// Module-level mocks
// ---------------------------------------------------------------------------

vi.mock('../../../src/core/config.js', () => ({
  getConfigValue: vi.fn(),
}));

vi.mock('../../../src/core/log.js', () => ({
  log: vi.fn(),
  Subsystems: { AUTH: 'Auth' },
  Status: { INFO: 'INFO', WARN: 'WARN', ERROR: 'ERROR', SUCCESS: 'SUCCESS' },
}));

// ---------------------------------------------------------------------------
// Test helpers
// ---------------------------------------------------------------------------

/** Build a minimal getConfigValue stub with preset provider list. */
function makeGcv(overrides = {}) {
  const defaults = {
    'server.url': 'http://localhost:8080',
    'auth.default_database': 'TestDB',
    'auth.oidc_providers': [
      {
        id: '500passwords',
        label: 'Sign in with 500 Passwords',
        icon: 'fa-key',
        start_url: '/api/auth/oidc/start',
      },
    ],
  };
  return vi.fn((key, defaultValue) => {
    const map = { ...defaults, ...overrides };
    return key in map ? map[key] : defaultValue;
  });
}

/** Build a window stub with a location.href setter spy. */
function makeWindowSpy() {
  const win = { location: { href: '' } };
  return win;
}

/** Build a fetch stub that resolves with a happy 200 envelope. */
function makeSuccessFetch(body = {}) {
  const defaultBody = {
    success: true,
    token: 'header.payload.signature',
    expires_at: '2026-12-31T00:00:00Z',
    user_id: 42,
    username: 'testuser',
    roles: ['user'],
    ...body,
  };
  return vi.fn().mockResolvedValue({
    ok: true,
    status: 200,
    headers: { get: () => 'application/json' },
    json: async () => defaultBody,
  });
}

/** Build a fetch stub that resolves with a 401. */
function make401Fetch(errorCode = 'handoff_invalid') {
  return vi.fn().mockResolvedValue({
    ok: false,
    status: 401,
    headers: { get: () => 'application/json' },
    json: async () => ({ error: errorCode }),
  });
}

/** Build a fetch stub that resolves with a non-401 error. */
function makeServerErrorFetch(status = 500) {
  return vi.fn().mockResolvedValue({
    ok: false,
    status,
    headers: { get: () => 'application/json' },
    json: async () => ({ error: 'internal_error' }),
  });
}

/** Build a fetch stub that rejects (network failure). */
function makeNetworkErrorFetch(message = 'Failed to fetch') {
  return vi.fn().mockRejectedValue(new TypeError(message));
}

// ---------------------------------------------------------------------------
// startOidc tests
// ---------------------------------------------------------------------------

describe('startOidc', () => {
  describe('URL construction', () => {
    it('builds the correct start URL with all params', () => {
      const gcv = makeGcv();
      const win = makeWindowSpy();

      startOidc('500passwords', '/queries', { getConfigValue: gcv, window: win });

      expect(win.location.href).toBe(
        'http://localhost:8080/api/auth/oidc/start?database=TestDB&provider=500passwords&return_to=%2Fqueries'
      );
    });

    it('builds the URL without return_to when not provided', () => {
      const gcv = makeGcv();
      const win = makeWindowSpy();

      startOidc('500passwords', null, { getConfigValue: gcv, window: win });

      const url = new URL(win.location.href);
      expect(url.searchParams.has('return_to')).toBe(false);
      expect(url.searchParams.get('database')).toBe('TestDB');
      expect(url.searchParams.get('provider')).toBe('500passwords');
    });

    it('adds prompt=none when deps.prompt is none', () => {
      const gcv = makeGcv();
      const win = makeWindowSpy();
      startOidc('500passwords', null, { getConfigValue: gcv, window: win, prompt: 'none' });
      expect(new URL(win.location.href).searchParams.get('prompt')).toBe('none');
    });

    it('builds the URL without return_to when it does not start with "/"', () => {
      const gcv = makeGcv();
      const win = makeWindowSpy();

      startOidc('500passwords', 'https://evil.com/steal', { getConfigValue: gcv, window: win });

      const url = new URL(win.location.href);
      expect(url.searchParams.has('return_to')).toBe(false);
    });

    it('omits database param when default_database is empty', () => {
      const gcv = makeGcv({ 'auth.default_database': '' });
      const win = makeWindowSpy();

      startOidc('500passwords', null, { getConfigValue: gcv, window: win });

      const url = new URL(win.location.href);
      expect(url.searchParams.has('database')).toBe(false);
    });

    it('uses provider.start_url when set', () => {
      const gcv = makeGcv({
        'auth.oidc_providers': [
          { id: '500passwords', start_url: '/custom/oidc/start' },
        ],
      });
      const win = makeWindowSpy();

      startOidc('500passwords', null, { getConfigValue: gcv, window: win });

      const url = new URL(win.location.href);
      expect(url.pathname).toBe('/custom/oidc/start');
    });

    it('returns the built URL string', () => {
      const gcv = makeGcv();
      const win = makeWindowSpy();

      const result = startOidc('500passwords', '/dashboard', { getConfigValue: gcv, window: win });

      expect(typeof result).toBe('string');
      expect(result).toContain('/api/auth/oidc/start');
      expect(result).toContain('return_to=%2Fdashboard');
    });
  });

  describe('window navigation', () => {
    it('assigns to window.location.href', () => {
      const gcv = makeGcv();
      const win = makeWindowSpy();

      startOidc('500passwords', null, { getConfigValue: gcv, window: win });

      expect(win.location.href).toContain('/api/auth/oidc/start');
    });

    it('still returns the URL when window is not provided', () => {
      const gcv = makeGcv();

      // No window injection — should not throw, just skips navigation.
      const result = startOidc('500passwords', null, { getConfigValue: gcv, window: null });

      expect(typeof result).toBe('string');
      expect(result).toContain('/api/auth/oidc/start');
    });
  });

  describe('error cases', () => {
    it('throws when providerId is missing', () => {
      const gcv = makeGcv();

      expect(() => startOidc('', null, { getConfigValue: gcv }))
        .toThrow('startOidc: providerId is required');
    });

    it('throws when providerId is not a string', () => {
      const gcv = makeGcv();

      expect(() => startOidc(null, null, { getConfigValue: gcv }))
        .toThrow('startOidc: providerId is required');
    });

    it('throws when provider id is not found in config', () => {
      const gcv = makeGcv();

      expect(() => startOidc('unknown-provider', null, { getConfigValue: gcv }))
        .toThrow('startOidc: unknown provider "unknown-provider"');
    });

    it('throws when oidc_providers is empty', () => {
      const gcv = makeGcv({ 'auth.oidc_providers': [] });

      expect(() => startOidc('500passwords', null, { getConfigValue: gcv }))
        .toThrow('startOidc: unknown provider "500passwords"');
    });

    it('throws when oidc_providers is missing from config', () => {
      const gcv = makeGcv({ 'auth.oidc_providers': null });

      expect(() => startOidc('500passwords', null, { getConfigValue: gcv }))
        .toThrow('startOidc: unknown provider "500passwords"');
    });
  });
});

// ---------------------------------------------------------------------------
// exchangeHandoff tests
// ---------------------------------------------------------------------------

describe('exchangeHandoff', () => {
  beforeEach(() => {
    vi.clearAllMocks();
  });

  describe('success path', () => {
    it('POSTs to the correct URL with the handoff code', async () => {
      const gcv = makeGcv();
      const fetchFn = makeSuccessFetch();

      await exchangeHandoff('abc123', { getConfigValue: gcv, fetch: fetchFn });

      expect(fetchFn).toHaveBeenCalledOnce();
      const [url, options] = fetchFn.mock.calls[0];
      expect(url).toBe('http://localhost:8080/api/auth/oidc/handoff');
      expect(options.method).toBe('POST');
      expect(JSON.parse(options.body)).toEqual({ handoff: 'abc123' });
    });

    it('uses credentials: "omit"', async () => {
      const gcv = makeGcv();
      const fetchFn = makeSuccessFetch();

      await exchangeHandoff('abc123', { getConfigValue: gcv, fetch: fetchFn });

      const [, options] = fetchFn.mock.calls[0];
      expect(options.credentials).toBe('omit');
    });

    it('sets Cache-Control: no-store header', async () => {
      const gcv = makeGcv();
      const fetchFn = makeSuccessFetch();

      await exchangeHandoff('abc123', { getConfigValue: gcv, fetch: fetchFn });

      const [, options] = fetchFn.mock.calls[0];
      expect(options.headers['Cache-Control']).toBe('no-store');
    });

    it('returns the parsed response envelope', async () => {
      const gcv = makeGcv();
      const fetchFn = makeSuccessFetch();

      const result = await exchangeHandoff('abc123', { getConfigValue: gcv, fetch: fetchFn });

      expect(result.success).toBe(true);
      expect(result.token).toBe('header.payload.signature');
      expect(result.user_id).toBe(42);
      expect(result.username).toBe('testuser');
      expect(Array.isArray(result.roles)).toBe(true);
      expect(result.expires_at).toBeTruthy();
    });
  });

  describe('401 handoff_invalid', () => {
    it('throws with code "handoff_invalid" on 401', async () => {
      const gcv = makeGcv();
      const fetchFn = make401Fetch();

      const err = await exchangeHandoff('bad-code', { getConfigValue: gcv, fetch: fetchFn })
        .catch(e => e);

      expect(err).toBeInstanceOf(Error);
      expect(err.code).toBe('handoff_invalid');
      expect(err.status).toBe(401);
    });

    it('includes the server error message in the thrown error', async () => {
      const gcv = makeGcv();
      const fetchFn = make401Fetch('handoff_invalid');

      const err = await exchangeHandoff('bad-code', { getConfigValue: gcv, fetch: fetchFn })
        .catch(e => e);

      expect(err.message).toMatch(/handoff_invalid/);
    });
  });

  describe('non-401 server error', () => {
    it('throws with code "server_error" on 500', async () => {
      const gcv = makeGcv();
      const fetchFn = makeServerErrorFetch(500);

      const err = await exchangeHandoff('x', { getConfigValue: gcv, fetch: fetchFn })
        .catch(e => e);

      expect(err.code).toBe('server_error');
      expect(err.status).toBe(500);
    });

    it('throws with code "server_error" on 503', async () => {
      const gcv = makeGcv();
      const fetchFn = makeServerErrorFetch(503);

      const err = await exchangeHandoff('x', { getConfigValue: gcv, fetch: fetchFn })
        .catch(e => e);

      expect(err.code).toBe('server_error');
    });
  });

  describe('network failure', () => {
    it('throws with code "network" on fetch rejection', async () => {
      const gcv = makeGcv();
      const fetchFn = makeNetworkErrorFetch('Failed to fetch');

      const err = await exchangeHandoff('x', { getConfigValue: gcv, fetch: fetchFn })
        .catch(e => e);

      expect(err.code).toBe('network');
    });

    it('includes the original failure message', async () => {
      const gcv = makeGcv();
      const fetchFn = makeNetworkErrorFetch('net::ERR_CONNECTION_REFUSED');

      const err = await exchangeHandoff('x', { getConfigValue: gcv, fetch: fetchFn })
        .catch(e => e);

      expect(err.message).toMatch(/net::ERR_CONNECTION_REFUSED/);
    });
  });

  describe('argument validation', () => {
    it('throws with code "network" when handoff is empty string', async () => {
      const gcv = makeGcv();
      const fetchFn = vi.fn();

      const err = await exchangeHandoff('', { getConfigValue: gcv, fetch: fetchFn })
        .catch(e => e);

      expect(err.code).toBe('network');
      expect(fetchFn).not.toHaveBeenCalled();
    });

    it('throws with code "network" when handoff is null', async () => {
      const gcv = makeGcv();
      const fetchFn = vi.fn();

      const err = await exchangeHandoff(null, { getConfigValue: gcv, fetch: fetchFn })
        .catch(e => e);

      expect(err.code).toBe('network');
      expect(fetchFn).not.toHaveBeenCalled();
    });

    it('throws with code "network" when fetch is unavailable', async () => {
      const gcv = makeGcv();
      vi.stubGlobal('fetch', undefined);

      const err = await exchangeHandoff('x', { getConfigValue: gcv })
        .catch(e => e);

      expect(err.code).toBe('network');
    });
  });
});
