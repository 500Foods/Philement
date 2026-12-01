import { describe, expect, it } from 'vitest';
import {
  findSectionRow,
  resolveSectionRestore,
  sectionRestoreDecision,
} from '../../../src/managers/profile-manager/profile-section-restore.js';

describe('profile section restore', () => {
  const rows = [
    { index: -1, label: 'Account', section: 'General' },
    { index: -8, label: 'Language', section: 'Formatting' },
  ];

  it('opens Account when nothing was saved', () => {
    expect(sectionRestoreDecision(null, rows)).toEqual({ action: 'default', index: -1 });
    expect(sectionRestoreDecision('', rows).action).toBe('default');
    expect(sectionRestoreDecision('nope', rows).action).toBe('default');
  });

  it('waits while the section list is empty', () => {
    expect(sectionRestoreDecision('-8', [])).toEqual({ action: 'wait', index: -8 });
    expect(sectionRestoreDecision('-8', null).action).toBe('wait');
  });

  it('restores a saved section that is present in the data', () => {
    const decision = sectionRestoreDecision('-8', rows);
    expect(decision.action).toBe('restore');
    expect(decision.index).toBe(-8);
    expect(decision.row.label).toBe('Language');
  });

  it('falls back when the saved section is gone', () => {
    expect(sectionRestoreDecision('44', rows).action).toBe('default');
  });

  it('uses the loaded list when the live rows omit the saved index', () => {
    const live = [{ index: 1, label: 'Row number' }];
    const decision = resolveSectionRestore('-8', live, rows);
    expect(decision.action).toBe('restore');
    expect(decision.row.label).toBe('Language');
  });

  it('waits for an empty table instead of opening the source list', () => {
    expect(resolveSectionRestore('-8', [], rows)).toEqual({ action: 'wait', index: -8 });
  });

  it('opens Account when neither list has the saved section', () => {
    expect(resolveSectionRestore('44', rows, rows).action).toBe('default');
  });

  it('finds a row inside a collapsed group', () => {
    const language = { getData: () => ({ index: -8, label: 'Language' }) };
    const table = {
      getRows: () => [],
      getGroups: () => [{
        getRows: () => [language],
        getSubGroups: () => [],
      }],
    };
    expect(findSectionRow(table, -8)).toBe(language);
  });
});
