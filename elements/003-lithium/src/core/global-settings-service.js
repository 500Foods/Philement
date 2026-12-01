import { log, Subsystems, Status } from './log.js';

class GlobalSettingsService {
  // Static method to get the global instance
  static getInstance() {
    if (!window.lithiumSettings) {
      window.lithiumSettings = new GlobalSettingsService();
    }
    return window.lithiumSettings;
  }

  // Compatibility methods for ProfileSettingsService API
  getSetting(path, defaultValue = null) {
    return this.get(path, defaultValue);
  }

  setSetting(path, value) {
    return this.set(path, value);
  }

  getSection(sectionKey) {
    const section = this._data[sectionKey];
    return section && typeof section === 'object' ? { ...section } : {};
  }

  constructor() {
    this._data = {};
    this._listeners = [];
    this._accountId = null;
    this._clientId = 'lithium';
    this._serverSyncTimer = null;
    this._isLoaded = false;
    this.storageKey = 'lithium_preferences';
    this._load();
  }

  _save() {
    this._notifyListeners();
    try {
      localStorage.setItem(this.storageKey, JSON.stringify(this._data));
    } catch (error) {
      log(Subsystems.CONFIG, Status.WARN, `Failed to persist settings to localStorage: ${error.message}`);
    }
  }

  _load() {
    try {
      const stored = localStorage.getItem(this.storageKey);
      this._data = stored ? JSON.parse(stored) : {};
    } catch (e) {
      log(Subsystems.CONFIG, Status.WARN, `Failed to load settings from localStorage: ${e.message}`);
      this._data = {};
    }
  }

  // Server sync methods
  async syncFromServer(api) {
    if (!this._accountId || !this._clientId || !api) return;

    try {
      const { authQuery } = await import('../shared/conduit.js');
      const rows = await authQuery(api, 73, {
        INTEGER: { ACCOUNTID: this._accountId },
        STRING: { CLIENTID: this._clientId }
      });

      if (rows && rows.length > 0) {
        const raw = rows[0].collection ?? {};
        this._data = typeof raw === 'string' ? JSON.parse(raw || '{}') : { ...raw };
        this._isLoaded = true;
        const bytes = typeof raw === 'string' ? raw.length : JSON.stringify(this._data).length;
        log(Subsystems.MANAGER, Status.SUCCESS, `User Profile Settings Retrieved - ${bytes} bytes`);
        this._save();
      } else {
        // Keep localStorage/_data; do not wipe. Seed the server row from what we have.
        log(Subsystems.MANAGER, Status.INFO, 'User Profile Settings Not Retrieved');
        this._isLoaded = true;
        await this.createToServer(api);
      }
    } catch (error) {
      log(Subsystems.MANAGER, Status.ERROR, `Failed to sync settings from server: ${error.message}`);
      // Keep whatever _load() already put in memory / localStorage
      this._isLoaded = true;
    }
  }

  async createToServer(api) {
    if (!this._accountId || !this._clientId || !api) return;

    try {
      const { authQuery } = await import('../shared/conduit.js');
      const collection = JSON.stringify(this._data);

      await authQuery(api, 75, {
        INTEGER: { ACCOUNTID: this._accountId },
        STRING: { CLIENTID: this._clientId, COLLECTION: collection }
      });
      log(Subsystems.MANAGER, Status.SUCCESS, 'User Profile Settings Created on Server');
    } catch (error) {
      log(Subsystems.MANAGER, Status.ERROR, `Failed to create server settings: ${error.message}`);
    }
  }

  async syncToServer(api) {
    if (!this._accountId || !this._clientId || !api) return;

    try {
      const { authQuery, authQueryResponse } = await import('../shared/conduit.js');
      const collection = JSON.stringify(this._data);
      const params = {
        INTEGER: { ACCOUNTID: this._accountId },
        STRING: { CLIENTID: this._clientId, COLLECTION: collection }
      };

      // 074 UPDATE succeeds with affected_rows 0 when no row exists — treat that as miss and CREATE.
      let updated = false;
      try {
        const response = await authQueryResponse(api, 74, params);
        const affected = Number(response?.affected_rows) || 0;
        if (affected > 0) {
          updated = true;
          log(Subsystems.MANAGER, Status.SUCCESS, 'User Profile Settings Updated on Server');
        } else {
          log(Subsystems.MANAGER, Status.INFO, 'User Profile Settings update matched 0 rows; creating');
        }
      } catch (_updateError) {
        log(Subsystems.MANAGER, Status.INFO, `User Profile Settings update failed; creating (${_updateError.message})`);
      }

      if (!updated) {
        try {
          await authQuery(api, 75, params);
          log(Subsystems.MANAGER, Status.SUCCESS, 'User Profile Settings Created on Server');
        } catch (_createError) {
          log(Subsystems.MANAGER, Status.ERROR, `Failed to create server settings: ${_createError.message}`);
        }
      }
    } catch (error) {
      log(Subsystems.MANAGER, Status.ERROR, `Failed to sync settings to server: ${error.message}`);
    }
  }

  setUserContext(accountId, clientId = 'lithium') {
    this._accountId = accountId;
    this._clientId = clientId;
  }

  /**
   * Clear all settings data (in-memory and localStorage).
   * Used for public/global logout to remove all local settings.
   */
  clear() {
    // Cancel any pending server syncs first
    if (this._serverSyncTimer) {
      clearTimeout(this._serverSyncTimer);
      this._serverSyncTimer = null;
    }

    this._data = {};
    this._isLoaded = false;
    this._accountId = null;
    this._clientId = 'lithium';

    try {
      localStorage.removeItem(this.storageKey);
    } catch (error) {
      log(Subsystems.CONFIG, Status.WARN, `Failed to clear settings from localStorage: ${error.message}`);
    }
    this._notifyListeners();
  }

  _scheduleServerSync() {
    if (this._serverSyncTimer) clearTimeout(this._serverSyncTimer);
    this._serverSyncTimer = setTimeout(() => {
      this._serverSyncTimer = null;
      if (window.lithiumApp && window.lithiumApp.api) {
        this.syncToServer(window.lithiumApp.api);
      }
    }, 2000);
  }

  // Flat access (for global settings like theme)
  get(path, defaultValue = null) {
    const keys = path.split('.');
    let current = this._data;
    for (const key of keys) {
      if (current && typeof current === 'object' && key in current) {
        current = current[key];
      } else {
        return defaultValue;
      }
    }
    return current;
  }

  set(path, value) {
    const keys = path.split('.');
    let current = this._data;
    for (let i = 0; i < keys.length - 1; i++) {
      const key = keys[i];
      if (!current[key] || typeof current[key] !== 'object') {
        current[key] = {};
      }
      current = current[key];
    }
    current[keys[keys.length - 1]] = value;
    this._save();
    this._scheduleServerSync();
    return this;
  }

  getAll() {
    return { ...this._data };
  }

  // Add removeSection method to GlobalSettingsService for Profile Manager
  removeSection(path) {
    const keys = path.split('.');
    if (keys.length === 1) {
      // Top-level key deletion
      delete this._data[keys[0]];
    } else {
      // Nested key deletion
      let current = this._data;
      for (let i = 0; i < keys.length - 1; i++) {
        const key = keys[i];
        if (!current[key] || typeof current[key] !== 'object') {
          return this;
        }
        current = current[key];
      }
      delete current[keys[keys.length - 1]];
    }
    this._save();
    this._scheduleServerSync();
    return this;
  }

  /**
   * Force an immediate server sync, bypassing the debounce.
   * Call this before logout to ensure pending changes are saved.
   */
  flush() {
    if (this._serverSyncTimer) {
      clearTimeout(this._serverSyncTimer);
      this._serverSyncTimer = null;
    }
    if (window.lithiumApp && window.lithiumApp.api) {
      this.syncToServer(window.lithiumApp.api);
    }
  }

  onChange(callback) {
    this._listeners.push(callback);
    return () => {
      const index = this._listeners.indexOf(callback);
      if (index > -1) this._listeners.splice(index, 1);
    };
  }

  _notifyListeners() {
    this._listeners.forEach(callback => {
      try {
        callback(this._data);
      } catch (_e) {
        console.error('Settings listener error:', _e);
      }
    });
  }
}

export default GlobalSettingsService;
