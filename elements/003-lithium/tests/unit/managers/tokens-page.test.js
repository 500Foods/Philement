import { describe, expect, it } from 'vitest';
import {
  roleLabels,
  tokenErrorMessage,
  tokenIssueBody,
  tokenIssueState,
  tokenNameOk,
} from '../../../src/managers/profile-manager/pages/tokens/token-form.js';

describe('token issue form', () => {
  it('accepts a name of letters, digits, spaces, and ._-', () => {
    expect(tokenNameOk('MCP laptop')).toBe(true);
    expect(tokenNameOk('A.B_C-1')).toBe(true);
    expect(tokenNameOk(' leading')).toBe(false);
    expect(tokenNameOk('trailing ')).toBe(false);
    expect(tokenNameOk('bad/name')).toBe(false);
    expect(tokenNameOk('')).toBe(false);
    expect(tokenNameOk('a'.repeat(65))).toBe(false);
  });

  it('requires a lifetime and at least one role, and stops at 20 tokens', () => {
    expect(tokenIssueState({ name: '', lifetime: '1d', roleIds: [1] }).ok).toBe(false);
    expect(tokenIssueState({ name: 'Laptop', lifetime: 'never', roleIds: [1] }).ok).toBe(false);
    expect(tokenIssueState({ name: 'Laptop', lifetime: '30d', roleIds: [] }).hint).toMatch(/role/i);
    expect(tokenIssueState({ name: 'Laptop', lifetime: '1y', roleIds: [2], activeCount: 20 }).ok).toBe(false);
    expect(tokenIssueState({ name: 'Laptop', lifetime: '1d', roleIds: [2, 1] }).ok).toBe(true);
  });

  it('sends the name, lifetime, and sorted role ids', () => {
    expect(tokenIssueBody({ name: 'Laptop', lifetime: '30d', roleIds: [4, 1] })).toEqual({
      name: 'Laptop',
      lifetime: '30d',
      roles: [1, 4],
    });
  });

  it('labels stored role ids from the account catalog', () => {
    const catalog = [{ id: 1, name: 'Staff' }, { id: 4, name: 'Admin' }];
    expect(roleLabels('4,1', catalog)).toBe('Admin, Staff');
    expect(roleLabels('9', catalog)).toBe('9');
    expect(roleLabels('', catalog)).toBe('');
  });

  it('reads the server message and keeps a fallback', () => {
    expect(tokenErrorMessage({ data: { message: 'Choose roles this account holds.' } }, 'fallback'))
      .toBe('Choose roles this account holds.');
    expect(tokenErrorMessage({}, 'Tokens are unavailable.')).toBe('Tokens are unavailable.');
  });
});
