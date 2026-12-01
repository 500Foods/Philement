/**
 * Profile Manager - Tokens page (index -7).
 *
 * Issues a named secret for another system. The secret is shown once.
 * The profile footer does not save this page.
 */

import { BaseSettingsPage } from '../settings-page-base.js';
import { log, Subsystems, Status } from '../../../../core/log.js';
import { toast } from '../../../../shared/toast.js';
import { confirmDialog } from '../../../../shared/confirm.js';
import { formatLoginTime } from '../login-history/page-login-history.js';
import {
  roleLabels,
  tokenErrorMessage,
  tokenIssueBody,
  tokenIssueState,
} from './token-form.js';

export class TokensPage extends BaseSettingsPage {
  constructor(options = {}) {
    super({ ...options, index: -7 });
    this.app = options.app || null;
    this._ac = new AbortController();
    this._tokens = [];
    this._roles = [];
    this._secret = null;
    this._busy = false;
    this._error = '';
  }

  async onInit() {
    this._bind();
    this._paintIssue();
    await this._load();
  }

  destroy() {
    this._clearSecret();
    this._ac.abort();
    super.destroy();
  }

  _bind() {
    const signal = this._ac.signal;
    const form = this.container?.querySelector('#token-issue-form');
    form?.addEventListener('submit', (event) => {
      event.preventDefault();
      this._issue();
    }, { signal });
    form?.addEventListener('input', () => this._paintIssue(), { signal });
    form?.addEventListener('change', () => this._paintIssue(), { signal });
    this.container?.querySelector('#token-rows')?.addEventListener('click', (event) => {
      const button = event.target.closest('[data-token-id]');
      if (!button) return;
      this._revoke(Number(button.dataset.tokenId), button.dataset.tokenName || 'this token');
    }, { signal });
    this.container?.querySelector('#token-copy')?.addEventListener('click', () => this._copy(), { signal });
    this.container?.querySelector('#token-done')?.addEventListener('click', () => this._clearSecret(), { signal });
  }

  _checked() {
    const boxes = this.container?.querySelectorAll('#token-roles input[type="checkbox"]:checked') || [];
    return [...boxes].map((box) => Number(box.value)).filter((id) => Number.isInteger(id) && id > 0);
  }

  _fields() {
    return {
      name: this.container?.querySelector('#token-name')?.value ?? '',
      lifetime: this.container?.querySelector('#token-lifetime')?.value ?? '',
      roleIds: this._checked(),
      activeCount: this._tokens.length,
    };
  }

  _paintIssue() {
    const state = tokenIssueState(this._fields());
    const hint = this.container?.querySelector('#token-issue-hint');
    const button = this.container?.querySelector('#token-issue-submit');
    if (hint) hint.textContent = this._error || state.hint;
    if (button) button.disabled = this._busy || !state.ok;
  }

  _paintRoles() {
    const box = this.container?.querySelector('#token-roles');
    if (!box) return;
    const selected = new Set(this._checked());
    box.replaceChildren();
    if (this._roles.length === 0) {
      const empty = document.createElement('p');
      empty.className = 'tok-hint';
      empty.textContent = 'This account has no roles to grant.';
      box.append(empty);
      return;
    }
    this._roles.forEach((role) => {
      const id = Number(role.id);
      const row = document.createElement('label');
      row.className = 'tok-check';
      const input = document.createElement('input');
      input.type = 'checkbox';
      input.value = String(id);
      input.checked = selected.has(id);
      const text = document.createElement('span');
      text.textContent = role.name || String(id);
      row.append(input, text);
      box.append(row);
    });
  }

  _cell(text) {
    const cell = document.createElement('span');
    cell.className = 'tok-cell';
    cell.textContent = text;
    return cell;
  }

  _paintList() {
    const hint = this.container?.querySelector('#token-list-hint');
    const list = this.container?.querySelector('#token-list');
    const rows = this.container?.querySelector('#token-rows');
    if (!rows || !list) return;
    rows.replaceChildren();
    if (this._tokens.length === 0) {
      list.hidden = true;
      if (hint) hint.textContent = this._error || 'No active tokens.';
      return;
    }
    list.hidden = false;
    if (hint && !this._error) hint.textContent = '';
    this._tokens.forEach((token) => {
      const row = document.createElement('div');
      row.className = 'tok-row';
      const used = document.createElement('span');
      used.className = 'tok-cell';
      const when = document.createElement('span');
      when.textContent = formatLoginTime(token.last_used_at);
      used.append(when);
      if (token.last_used_ip) {
        const ip = document.createElement('span');
        ip.className = 'tok-meta';
        ip.textContent = String(token.last_used_ip);
        used.append(ip);
      }
      const button = document.createElement('button');
      button.type = 'button';
      button.className = 'tok-button';
      button.dataset.tokenId = String(token.id);
      button.dataset.tokenName = token.name || '';
      button.textContent = 'Revoke';
      button.disabled = this._busy;
      row.append(
        this._cell(token.name || ''),
        this._cell(token.hint || ''),
        this._cell(roleLabels(token.roles, this._roles)),
        this._cell(formatLoginTime(token.created_at)),
        this._cell(formatLoginTime(token.expires_at)),
        used,
        button,
      );
      rows.append(row);
    });
  }

  _showSecret(secret) {
    this._secret = secret;
    const panel = this.container?.querySelector('#token-secret-panel');
    const node = this.container?.querySelector('#token-secret');
    const issue = this.container?.querySelector('#token-issue-panel');
    if (node) node.textContent = secret;
    if (panel) panel.hidden = false;
    if (issue) issue.hidden = true;
  }

  _clearSecret() {
    const node = this.container?.querySelector('#token-secret');
    const panel = this.container?.querySelector('#token-secret-panel');
    const issue = this.container?.querySelector('#token-issue-panel');
    if (node) node.textContent = '';
    this._secret = null;
    if (panel) panel.hidden = true;
    if (issue) issue.hidden = false;
  }

  async _load() {
    const api = this.app?.api;
    if (!api) {
      this._error = 'The server connection is missing.';
      this._paintList();
      this._paintIssue();
      return;
    }
    try {
      const data = await api.get('auth/tokens');
      this._tokens = Array.isArray(data?.tokens) ? data.tokens : [];
      this._roles = Array.isArray(data?.roles) ? data.roles : [];
      this._error = '';
    } catch (error) {
      this._tokens = [];
      this._roles = [];
      this._error = tokenErrorMessage(error, 'Tokens are unavailable.');
      log(Subsystems.MANAGER, Status.WARN, `[TokensPage] List failed (${error?.status ?? 'error'})`);
    }
    this._paintRoles();
    this._paintList();
    this._paintIssue();
  }

  async _issue() {
    const fields = this._fields();
    const state = tokenIssueState(fields);
    if (!state.ok || this._busy) return;
    const api = this.app?.api;
    if (!api) {
      toast.error('Token not issued', { description: 'The server connection is missing.', duration: 5000 });
      return;
    }
    this._busy = true;
    this._paintIssue();
    try {
      const data = await api.post('auth/tokens', tokenIssueBody(fields));
      const secret = typeof data?.token === 'string' ? data.token : '';
      const name = this.container?.querySelector('#token-name');
      if (name) name.value = '';
      if (secret) {
        this._showSecret(secret);
        toast.success('Token issued', { description: 'Copy the secret now. It will not be shown again.', duration: 5000 });
      } else {
        toast.error('Token not shown', { description: 'The server did not return the secret.', duration: 6000 });
      }
      await this._load();
      if (!secret) {
        this._error = 'The server did not return the secret.';
        this._paintIssue();
      }
    } catch (error) {
      const message = tokenErrorMessage(error, 'The token was not issued.');
      this._error = message;
      log(Subsystems.MANAGER, Status.WARN, `[TokensPage] Issue failed (${error?.status ?? 'error'})`);
      toast.error('Token not issued', { description: message, duration: 6000 });
    } finally {
      this._busy = false;
      this._paintIssue();
      this._paintList();
    }
  }

  async _copy() {
    const secret = this._secret;
    if (!secret) return;
    try {
      await navigator.clipboard.writeText(secret);
      this._clearSecret();
      toast.success('Token copied', { description: 'It will not be shown again.', duration: 4000 });
    } catch {
      log(Subsystems.MANAGER, Status.WARN, '[TokensPage] Copy failed');
      toast.error('Token not copied', { description: 'Select the secret, copy it, then choose Done.', duration: 6000 });
    }
  }

  async _revoke(id, name) {
    if (!Number.isInteger(id) || id <= 0 || this._busy) return;
    const confirmed = await confirmDialog({
      title: 'Revoke token',
      message: `Revoke ${name}? The other system will no longer be able to exchange it.`,
      confirmLabel: 'Revoke',
      danger: true,
    });
    if (!confirmed) return;
    const api = this.app?.api;
    if (!api) {
      toast.error('Token not revoked', { description: 'The server connection is missing.', duration: 5000 });
      return;
    }
    this._busy = true;
    this._paintList();
    try {
      await api.post('auth/tokens/revoke', { id });
      toast.success('Token revoked', { description: name, duration: 4000 });
      await this._load();
    } catch (error) {
      const message = tokenErrorMessage(error, 'The token was not revoked.');
      log(Subsystems.MANAGER, Status.WARN, `[TokensPage] Revoke failed (${error?.status ?? 'error'})`);
      toast.error('Token not revoked', { description: message, duration: 6000 });
    } finally {
      this._busy = false;
      this._paintList();
      this._paintIssue();
    }
  }
}

export default TokensPage;
