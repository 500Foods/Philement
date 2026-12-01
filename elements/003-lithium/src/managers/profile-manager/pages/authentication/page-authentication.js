/**
 * Profile Manager - Authentication page (index -6).
 *
 * This session's sign-in time and method, a Keycloak account link when
 * the session came from an IdP, and a Lithium password change.
 * The profile footer does not save this page.
 */

import { BaseSettingsPage } from '../settings-page-base.js';
import { getClaims, retrieveJWT } from '../../../../core/jwt.js';
import { log, Subsystems, Status } from '../../../../core/log.js';
import { toast } from '../../../../shared/toast.js';
import { formatLoginTime } from '../login-history/page-login-history.js';
import {
  accountPasswordLink,
  methodLabel,
  passwordChangeBody,
  passwordChangeState,
  sessionFromClaims,
  sessionSignedInText,
} from './password-form.js';

const REVEALS = [
  ['#auth-current', '#auth-current-reveal'],
  ['#auth-new', '#auth-new-reveal'],
  ['#auth-confirm', '#auth-confirm-reveal'],
];

export class AuthenticationPage extends BaseSettingsPage {
  constructor(options = {}) {
    super({ ...options, index: -6 });
    this.app = options.app || null;
    this._ac = new AbortController();
    this._account = null;
    this._sending = false;
    this._error = '';
  }

  async onInit() {
    this._bind();
    this._paintSession();
    this._paintForm();
    await this._loadAccount();
  }

  destroy() {
    this._ac.abort();
    super.destroy();
  }

  _claims() {
    return getClaims(retrieveJWT());
  }

  _bind() {
    const signal = this._ac.signal;
    const form = this.container?.querySelector('#auth-password-form');
    form?.addEventListener('submit', (event) => {
      event.preventDefault();
      this._submit();
    }, { signal });
    form?.addEventListener('input', () => {
      this._error = '';
      this._paintForm();
    }, { signal });
    REVEALS.forEach(([inputSel, buttonSel]) => {
      const input = this.container?.querySelector(inputSel);
      const button = this.container?.querySelector(buttonSel);
      button?.addEventListener('click', () => this._toggle(input, button), { signal });
    });
  }

  _paintSession() {
    const session = sessionFromClaims(this._claims());
    const signedIn = this.container?.querySelector('#auth-signed-in');
    const method = this.container?.querySelector('#auth-method');
    if (signedIn) signedIn.textContent = sessionSignedInText(session.iat, formatLoginTime);
    if (method) method.textContent = methodLabel(session, this._account);
    this._paintLink(session);
  }

  _paintLink(session) {
    const row = this.container?.querySelector('#auth-idp-row');
    const label = this.container?.querySelector('#auth-idp-label');
    const link = this.container?.querySelector('#auth-idp-link');
    const url = session?.provider ? accountPasswordLink(this._account) : null;
    const name = methodLabel(session, this._account);
    if (!row || !link) return;
    if (!url) {
      row.hidden = true;
      link.removeAttribute('href');
      link.textContent = 'Change password';
      return;
    }
    row.hidden = false;
    if (label) label.textContent = 'Provider';
    link.href = url;
    link.textContent = `Change password at ${name}`;
  }

  _fields() {
    return {
      current: this.container?.querySelector('#auth-current')?.value ?? '',
      next: this.container?.querySelector('#auth-new')?.value ?? '',
      confirm: this.container?.querySelector('#auth-confirm')?.value ?? '',
    };
  }

  _paintForm() {
    const state = passwordChangeState(this._fields());
    const hint = this.container?.querySelector('#auth-password-hint');
    const button = this.container?.querySelector('#auth-password-submit');
    if (hint) hint.textContent = this._error || state.hint;
    if (button) button.disabled = this._sending || !state.ok;
  }

  _toggle(input, button) {
    if (!input || !button) return;
    const show = input.type === 'password';
    input.type = show ? 'text' : 'password';
    button.textContent = show ? 'Hide' : 'Show';
    button.setAttribute('aria-pressed', show ? 'true' : 'false');
  }

  async _loadAccount() {
    const api = this.app?.api;
    if (!api) return;
    try {
      this._account = await api.get('auth/oidc/account');
    } catch (error) {
      log(Subsystems.MANAGER, Status.WARN, `[AuthenticationPage] Account link unavailable (${error?.status ?? 'error'})`);
      this._account = null;
    }
    this._paintSession();
  }

  _clearPasswords() {
    this._error = '';
    ['#auth-current', '#auth-new', '#auth-confirm'].forEach((sel) => {
      const input = this.container?.querySelector(sel);
      if (input) input.value = '';
    });
    this._paintForm();
  }

  async _submit() {
    const state = passwordChangeState(this._fields());
    if (!state.ok || this._sending) return;
    const api = this.app?.api;
    if (!api) {
      toast.error('Password not changed', { description: 'The server connection is missing.', duration: 5000 });
      return;
    }
    this._sending = true;
    this._paintForm();
    try {
      await api.post('auth/password', passwordChangeBody(this._fields()));
      this._clearPasswords();
      toast.success('Password changed', { description: 'This session stays signed in.', duration: 4000 });
    } catch (error) {
      const message = error?.data?.message || 'The password was not changed.';
      this._error = message;
      log(Subsystems.MANAGER, Status.WARN, `[AuthenticationPage] Password change failed (${error?.status ?? 'error'})`);
      toast.error('Password not changed', { description: message, duration: 6000 });
    } finally {
      this._sending = false;
      this._paintForm();
    }
  }
}

export default AuthenticationPage;
