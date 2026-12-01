import { describe, expect, it } from 'vitest';
import {
  accountPasswordLink,
  methodLabel,
  passwordChangeBody,
  passwordChangeState,
  sessionFromClaims,
  sessionSignedInText,
} from '../../../src/managers/profile-manager/pages/authentication/password-form.js';

describe('authentication password form', () => {
  it('reads a password session and an IdP session from the JWT', () => {
    expect(sessionFromClaims({ iat: 1700000000 })).toEqual({ provider: null, iat: 1700000000 });
    expect(sessionFromClaims({ idp_provider: ' 500passwords ', iat: 10 })).toEqual({
      provider: '500passwords',
      iat: 10,
    });
    expect(sessionFromClaims(null)).toEqual({ provider: null, iat: 0 });
  });

  it('formats the original sign-in and leaves a missing clock blank', () => {
    expect(sessionSignedInText(0, () => 'nope')).toBe('-');
    expect(sessionSignedInText(1700000000, (iso) => iso)).toBe('2023-11-14T22:13:20.000Z');
  });

  it('labels a password session and prefers the provider label', () => {
    expect(methodLabel({ provider: null }, null)).toBe('Password');
    expect(methodLabel({ provider: '500passwords' }, { label: '500 Passwords' })).toBe('500 Passwords');
    expect(methodLabel({ provider: '500passwords' }, null)).toBe('500passwords');
  });

  it('accepts an http(s) account link and drops anything else', () => {
    expect(accountPasswordLink({ url: 'https://www.500passwords.com/realms/festival/account/account-security/signing-in' }))
      .toMatch(/^https:\/\/www\.500passwords\.com\//);
    expect(accountPasswordLink({ url: 'javascript:alert(1)' })).toBeNull();
    expect(accountPasswordLink({ url: null })).toBeNull();
    expect(accountPasswordLink(null)).toBeNull();
  });

  it('enables the change only when the new password is valid and different', () => {
    expect(passwordChangeState({ current: '', next: '', confirm: '' }).reason).toBe('incomplete');
    expect(passwordChangeState({ current: 'old-password', next: 'short', confirm: 'short' }).reason).toBe('length');
    expect(passwordChangeState({ current: 'old-password', next: 'new-password', confirm: 'other-password' }).reason).toBe('mismatch');
    expect(passwordChangeState({ current: 'same-password', next: 'same-password', confirm: 'same-password' }).reason).toBe('unchanged');
    expect(passwordChangeState({ current: 'old-password', next: 'new-password', confirm: 'new-password' }).ok).toBe(true);
  });

  it('sends the two passwords and no hash', () => {
    expect(passwordChangeBody({ current: 'old-password', next: 'new-password' })).toEqual({
      current_password: 'old-password',
      new_password: 'new-password',
    });
    expect(passwordChangeBody({ current: 'a', next: 'b' }).password_hash).toBeUndefined();
  });
});
