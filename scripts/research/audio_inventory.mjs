// Metadata-only local discovery. Does not decode audio, choose a holdout, or grant usage rights.
// Usage: node audio_inventory.mjs OUTPUT_JSON ROOT [ROOT ...]
import { lstat, readdir, realpath, writeFile } from 'node:fs/promises';
import path from 'node:path';
import { pathToFileURL } from 'node:url';

const audioName = /\.(wav|aif|aiff|flac|mp3|m4a)$/i;
const skippedDirectories = new Set(['node_modules', '.git', 'target', 'build', 'build-universal',
  'vendor', 'JUCE', '.Trash', '.Trashes', '.Spotlight-V100', '.fseventsd']);

// Hidden files are counted and no ignore file is read. Symlinks are neither followed nor listed.
// A folder that cannot be read is recorded instead of silently shrinking the corpus.
async function discover(root, failures) {
  const files = [], pending = [root];
  while (pending.length) {
    const directory = pending.pop();
    let children;
    try { children = await readdir(directory, { withFileTypes: true }); }
    catch { failures.push({ path: directory, reason: 'directory_unreadable' }); continue; }
    for (const child of children) {
      const full = path.join(directory, child.name);
      if (child.isDirectory()) { if (!skippedDirectories.has(child.name)) pending.push(full); }
      else if (child.isFile() && audioName.test(child.name) && !child.name.startsWith('._'))
        files.push(full);
    }
  }
  return files;
}

export async function inventory(roots) {
  const entries = [], failures = [], seen = new Set();
  for (const requested of roots) {
    const root = await realpath(requested);
    if (!(await lstat(root)).isDirectory()) throw new Error('Input root must be a directory');
    for (const file of (await discover(root, failures)).sort()) {
      if (seen.has(file)) continue;
      seen.add(file);
      try {
        const stat = await lstat(file);
        if (!stat.isFile() || stat.isSymbolicLink()) continue;
        const relative = path.relative(root, file);
        entries.push({ path: file, root, relative, bytes: stat.size,
          modified_ms: stat.mtimeMs, extension: path.extname(file).toLowerCase(),
          top_directory: relative.split(path.sep)[0],
          assignment: 'unassigned', song_identity: null, annotation: 'not_checked',
          isolation: 'metadata_only_not_a_fresh_holdout_claim' });
      } catch { failures.push({ path: file, reason: 'metadata_unavailable' }); }
    }
  }
  const byRoot = {}, byExtension = {};
  for (const entry of entries) {
    byRoot[entry.root] ??= { files: 0, bytes: 0 };
    byRoot[entry.root].files++;
    byRoot[entry.root].bytes += entry.bytes;
    byExtension[entry.extension] = (byExtension[entry.extension] ?? 0) + 1;
  }
  return { schema: 'hypha.research.audio-inventory.v1', payload_read: false,
    product_qualified: false, usage_permission: 'must_be_confirmed_for_selected_sources',
    files: entries.length, bytes: entries.reduce((sum, item) => sum + item.bytes, 0),
    by_root: byRoot, by_extension: byExtension, failures, entries };
}

async function main() {
  const [output, ...roots] = process.argv.slice(2);
  if (!output || roots.length === 0) throw new Error('Usage: audio_inventory.mjs OUTPUT_JSON ROOT [ROOT ...]');
  const report = await inventory(roots);
  // Exclusive create protects existing reports and any accidentally supplied source file.
  await writeFile(output, `${JSON.stringify(report, null, 2)}\n`, { flag: 'wx', mode: 0o600 });
  console.log(JSON.stringify({ files: report.files, bytes: report.bytes,
    by_root: report.by_root, by_extension: report.by_extension, failures: report.failures.length }));
}

if (process.argv[1] && import.meta.url === pathToFileURL(path.resolve(process.argv[1])).href)
  main().catch(error => { console.error(error.message); process.exitCode = 1; });
