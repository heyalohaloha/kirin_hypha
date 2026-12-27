// Metadata consistency only, after the existing package-input verification.
export function hasInstallerAaxRolePair(records, provenance, identity) {
  if (!records.length && !provenance) return false;
  const roles = records.map(record => record.role).sort();
  if (roles.join('/') !== 'POST/PRE') throw new Error('Windows AAX installer requires one PRE and one POST');
  const source = provenance?.manifest?.source;
  if (!source || !identity.commit || !identity.bNumber
      || source.commit !== identity.commit || source.b_number !== identity.bNumber)
    throw new Error('Windows AAX installer manifest requires the same source as its payload');
  return true;
}
