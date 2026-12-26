/**
 * @file shareFile.test.ts
 * @brief Shared files: the copy in the cache is there for the share sheet and deleted later.
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

import * as FileSystem from 'expo-file-system';
import * as Sharing from 'expo-sharing';

import type { Disk } from '../../testing/fakeFileSystem';
import { cleanSharedFiles, shareFile } from '../shareFile';

jest.mock('expo-file-system', () => jest.requireActual('../../testing/fakeFileSystem').fakeFileSystem());
jest.mock('expo-sharing', () => ({ isAvailableAsync: jest.fn(async () => true), shareAsync: jest.fn(async () => {}) }));

const { disk } = FileSystem as unknown as { disk: Disk };
const sharing = Sharing as jest.Mocked<typeof Sharing>;
const FILE = { fileName: 'a.xlsx', mimeType: 'application/x', data: new Uint8Array([1, 2, 3]) };
const PATH = 'file:///Doğan app/cache/shared/a.xlsx';

beforeEach(() => {
  jest.useFakeTimers();
  disk.clear();
});

afterEach(() => jest.useRealTimers());

it('gives the file to the share sheet and deletes the copy a minute later', async () => {
  sharing.shareAsync.mockImplementationOnce(async (uri) => {
    expect(disk.get(uri)).toEqual(FILE.data);
  });
  await shareFile(FILE);
  expect(sharing.shareAsync).toHaveBeenCalledWith(PATH, { mimeType: 'application/x', dialogTitle: 'Export a.xlsx' });
  expect(disk.has(PATH)).toBe(true); // the other app may still read it
  jest.advanceTimersByTime(60_000);
  expect(disk.has(PATH)).toBe(false);
});

it('deletes the copy of an earlier export, also after a failure', async () => {
  sharing.shareAsync.mockRejectedValueOnce(new Error('no app'));
  await expect(shareFile(FILE)).rejects.toThrow('no app');
  await shareFile({ ...FILE, fileName: 'b.txt' });
  expect([...disk.keys()]).toEqual(['file:///Doğan app/cache/shared/b.txt']);
  cleanSharedFiles();
  expect(disk.size).toBe(0);
  jest.advanceTimersByTime(60_000); // the timers find nothing left to delete
});

it('writes nothing if the device cannot share', async () => {
  sharing.isAvailableAsync.mockResolvedValueOnce(false);
  await expect(shareFile(FILE)).rejects.toThrow('Sharing is not available on this device.');
  expect(disk.size).toBe(0);
});
