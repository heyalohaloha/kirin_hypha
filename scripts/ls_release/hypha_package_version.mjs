import fs from 'node:fs';
import path from 'node:path';

const roles = ['hypha_pre', 'hypha_post'];
const semver = '([0-9]+\\.[0-9]+\\.[0-9]+)';
const versionLine = new RegExp(`^version\\s*=\\s*"${semver}"[ \\t]*(?:#.*)?$`, 'm');

// One packaging version for both requested roles and their local lock entries.
// Ignore dependency tables and Cargo's own lock-file schema version.
export function readHyphaPackageVersion(root) {
  const roleVersions = roles.map(role => {
    const relativePath = `crates/${role}/Cargo.toml`;
    const contents = fs.readFileSync(path.join(root, relativePath), 'utf8');
    const section = contents.match(/^\[package\][ \t]*\r?\n([\s\S]*?)(?=^\[|(?![\s\S]))/m)?.[1];
    const names = [...(section ?? '').matchAll(/^name\s*=\s*"([^"]+)"[ \t]*(?:#.*)?$/gm)];
    const nameFields = [...(section ?? '').matchAll(/^name\s*=/gm)];
    if (names.length !== 1 || nameFields.length !== 1 || names[0][1] !== role)
      throw new Error(`Hypha package name mismatch in ${relativePath} [package]`);
    const versionFields = [...(section ?? '').matchAll(/^version\s*=/gm)];
    if (versionFields.length !== 1)
      throw new Error(`Hypha package version declaration must be singular in ${relativePath} [package]`);
    const version = section?.match(versionLine)?.[1];
    if (!version) throw new Error(`Hypha packaging version missing in ${relativePath} [package]`);
    return version;
  });
  if (roleVersions[0] !== roleVersions[1]) {
    throw new Error(`Hypha packaging version mismatch: PRE ${roleVersions[0]}, POST ${roleVersions[1]}`);
  }
  const lock = fs.readFileSync(path.join(root, 'Cargo.lock'), 'utf8');
  const packages = lock.split(/^\[\[package\]\][ \t]*\r?$/m).slice(1);
  for (const role of roles) {
    const candidate = packages.filter(p => p.match(/^name\s*=\s*"([^"]+)"/m)?.[1] === role
      && !/^source\s*=/m.test(p));
    if (candidate.length !== 1 || candidate[0].match(versionLine)?.[1] !== roleVersions[0]) {
      throw new Error(`Hypha packaging version mismatch: Cargo.lock ${role} must match ${roleVersions[0]}`);
    }
  }
  return roleVersions[0];
}
