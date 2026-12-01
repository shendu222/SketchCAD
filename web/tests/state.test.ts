import { describe, expect, it } from 'vitest';
import { AppStore } from '../src/state';
import { translate } from '../src/i18n';

describe('AppStore', () => {
  it('detects main client from session state', () => {
    const store = new AppStore();
    store.patch({ clientId: 'client-a', mainClientId: '' });
    expect(store.isMainClient()).toBe(false);
    store.patch({ mainClientId: 'client-a' });
    expect(store.isMainClient()).toBe(true);
    store.patch({ clientId: 'client-b' });
    expect(store.isMainClient()).toBe(false);
  });

  it('switches Chinese and English labels', () => {
    expect(translate('zh', 'confirm')).toBe('确认');
    expect(translate('en', 'confirm')).toBe('Confirm');
  });
});
