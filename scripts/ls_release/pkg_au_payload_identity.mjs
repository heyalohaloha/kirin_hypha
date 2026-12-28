// Metadata gate on the source bundle, not attestation that AU is registered by a host.
export function validateAuPayload(components, role) {
  const subtype = {PRE: 'Khpr', POST: 'Khpo'}[role];
  if (!subtype || !Array.isArray(components) || components.length !== 1)
    throw new Error('Expected exactly one audio component for ' + role);
  const [entry] = components;
  if (!entry || entry.type !== 'aufx' || entry.manufacturer !== 'Kirn' || entry.subtype !== subtype)
    throw new Error('AU registrar tuple mismatch for ' + role);
  return entry;
}
