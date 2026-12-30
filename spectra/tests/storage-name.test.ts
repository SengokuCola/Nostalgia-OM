import { afterEach, expect, it, vi } from 'vitest';
import { storageName } from '../src/storage-name';

afterEach(() => { vi.unstubAllGlobals(); });

it('uses the new database for fresh profiles and preserves an existing binding', async () => {
  const name = 'spectra.storage.handles.v1';
  const previous = name.replace('spectra', 'amberroom');
  const databases: {name: string}[] = [];
  vi.stubGlobal('indexedDB', { databases: async () => databases });
  expect(await storageName(name)).toBe(name);
  databases.push({name: previous});
  expect(await storageName(name)).toBe(previous);
  databases.push({name});
  expect(await storageName(name)).toBe(name);
});
