import { readFileSync } from 'node:fs';
import { resolve } from 'node:path';
import { describe, expect, it, vi } from 'vitest';
import { RollCabinet } from '../src/cabinet';
import { emptyBank } from '../src/om3';
import { extractOrfThumbFromFile } from '../src/raw';
import {
  PhotoMissingError,
  PhotoPermissionError,
  resolvePhotoFile,
  type FsFileHandle,
  type StoredPhoto,
} from '../src/gallery-store';

describe('disk cabinet.json format & path-referenced gallery', () => {
  it('pretty-printed cabinet.json round-trips losslessly through RollCabinet', () => {
    const bank = emptyBank();
    const cabinet = new RollCabinet();
    const compact = cabinet.encode('Default', { Default: bank });
    const pretty = JSON.stringify(JSON.parse(compact), null, 2);
    const decoded = RollCabinet.decode(pretty);
    expect(decoded.current).toBe('Default');
    expect(Object.keys(decoded.lists)).toEqual(['Default']);
  });

  it('resolves web FileSystemFileHandle without copying file blobs', async () => {
    const fakeFile = new File([new Uint8Array([1, 2, 3, 4])], 'P1250001.ORF', {
      type: 'image/x-olympus-orf',
    });
    const handle: FsFileHandle = {
      kind: 'file',
      name: 'P1250001.ORF',
      queryPermission: vi.fn().mockResolvedValue('granted'),
      requestPermission: vi.fn().mockResolvedValue('granted'),
      getFile: vi.fn().mockResolvedValue(fakeFile),
    };
    const photo: StoredPhoto = {
      id: 'ref-1',
      source: 'web-handle',
      name: 'P1250001.ORF',
      isOrf: true,
      handle,
      exists: true,
      thumbnail: 'data:image/jpeg;base64,/9j/',
    };

    const resolved = await resolvePhotoFile(photo, { allowPrompt: false });
    expect(resolved).toBe(fakeFile);
    expect(handle.getFile).toHaveBeenCalledTimes(1);
    expect(handle.requestPermission).not.toHaveBeenCalled();
  });

  it('throws PhotoPermissionError when handle needs user gesture, then succeeds on gesture', async () => {
    const fakeFile = new File([new Uint8Array([9, 8])], 'P1250002.ORF');
    let perm: 'prompt' | 'granted' = 'prompt';
    const handle: FsFileHandle = {
      kind: 'file',
      name: 'P1250002.ORF',
      queryPermission: vi.fn(async () => perm),
      requestPermission: vi.fn(async () => {
        perm = 'granted';
        return perm;
      }),
      getFile: vi.fn().mockResolvedValue(fakeFile),
    };
    const photo: StoredPhoto = {
      id: 'ref-2',
      source: 'web-handle',
      name: 'P1250002.ORF',
      isOrf: true,
      handle,
      exists: true,
    };

    await expect(resolvePhotoFile(photo, { allowPrompt: false })).rejects.toBeInstanceOf(
      PhotoPermissionError,
    );
    const resolved = await resolvePhotoFile(photo, { allowPrompt: true });
    expect(resolved).toBe(fakeFile);
    expect(handle.requestPermission).toHaveBeenCalledTimes(1);
  });

  it('throws PhotoMissingError when original file was moved or deleted', async () => {
    const notFound = Object.assign(new Error('missing'), { name: 'NotFoundError' });
    const handle: FsFileHandle = {
      kind: 'file',
      name: 'DELETED.ORF',
      queryPermission: vi.fn().mockResolvedValue('granted'),
      getFile: vi.fn().mockRejectedValue(notFound),
    };
    const photo: StoredPhoto = {
      id: 'ref-3',
      source: 'web-handle',
      name: 'DELETED.ORF',
      isOrf: true,
      handle,
      exists: true,
    };

    await expect(resolvePhotoFile(photo, { allowPrompt: true })).rejects.toBeInstanceOf(
      PhotoMissingError,
    );
  });

  it('extracts embedded JPEG thumbnail and EXIF orientation from real OM-3 ORF header only', async () => {
    const orfPath = resolve(__dirname, '../public/samples/raw/P1288264.ORF');
    const bytes = readFileSync(orfPath);
    const blob = new Blob([bytes], { type: 'image/x-olympus-orf' });
    const extracted = await extractOrfThumbFromFile(blob);
    expect(extracted).not.toBeNull();
    expect(extracted!.orientation).toBe(8);
    expect(extracted!.blob.size).toBeGreaterThan(1024);
    expect(extracted!.blob.size).toBeLessThan(65536);
    const sig = new Uint8Array(await extracted!.blob.slice(0, 2).arrayBuffer());
    expect([sig[0], sig[1]]).toEqual([0xff, 0xd8]);
  });
});
