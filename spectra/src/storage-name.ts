// Keep existing browser file permissions and gallery references on upgrade.
export async function storageName(name: string): Promise<string> {
  const previous = name.replace(/^spectra\./, 'amberroom.');
  if (!indexedDB.databases) return previous;
  const databases = await indexedDB.databases();
  return databases.some(db => db.name === previous) && !databases.some(db => db.name === name)
    ? previous : name;
}
