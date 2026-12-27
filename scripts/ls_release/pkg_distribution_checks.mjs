// Installer JavaScript API only. No privileged command/probe from the GUI.
const xml = s => String(s).replaceAll('&','&amp;').replaceAll('<','&lt;').replaceAll('>','&gt;').replaceAll('"','&quot;');
const messages={
 en:{os:'Kirin Hypha requires macOS 12 or later. Update macOS or select a supported volume.',space:'The selected volume has insufficient free space. Free space or select a different supported volume.',target:'Installer cannot determine the selected volume. Reconnect or select an installation volume.'},
 ja:{os:'Kirin HyphaにはmacOS 12以降が必要です。macOSを更新するか、対応するボリュームを選択してください。',space:'選択したボリュームの空き容量が不足しています。空き容量を確保するか、対応する別のボリュームを選択してください。',target:'インストール先を確認できません。ボリュームを接続し直すか、インストール先を選択してください。'}
};
export function distributionChecks(minimumKB){
 if(!Number.isSafeInteger(minimumKB)||minimumKB<1)throw Error('Invalid payload size');
 // Installer's engine supplies system and my; ES5 syntax for supported hosts.
 return `function reject(reason) {
  my.result.type = 'Fatal';
  my.result.message = system.localizedString('hypha.' + reason);
  return false;
}
function installationCheck() {
  var version = system.version && system.version.ProductVersion;
  if (!version || system.compareVersions(version, '12.0') < 0) return reject('os');
  return true;
}
function volumeCheck() {
  if (!my.target || !my.target.mountpoint || !my.target.systemVersion) return reject('target');
  if (system.compareVersions(my.target.systemVersion, '12.0') < 0) return reject('os');
  if (typeof my.target.availableKilobytes !== 'number' || !isFinite(my.target.availableKilobytes)) return reject('target');
  if (my.target.availableKilobytes < ${minimumKB}) return reject('space');
  // Installer JS cannot reliably attest an external filesystem's eventual
  // privileged write, symlink identity or rename. Preinstall verifies those.
  return true;
}`;
}
export function buildPkgDistribution({version,componentId,productId,packageFile,minimumKB}){
 if(!/^\d+\.\d+\.\d+$/.test(version)||![componentId,productId].every(s=>/^[a-zA-Z0-9.-]+$/.test(s))||!/^[-A-Za-z0-9.]+\.pkg$/.test(packageFile))throw Error('Invalid package identity');
 const script=distributionChecks(minimumKB);
 const distribution=`<?xml version="1.0" encoding="utf-8"?>
<installer-gui-script minSpecVersion="2">
 <title>Kirin Hypha</title>
 <product id="${xml(productId)}" version="${xml(version)}"/>
 <options customize="never" require-scripts="true" hostArchitectures="arm64,x86_64"/>
 <domains enable_localSystem="true" enable_currentUserHome="false" enable_anywhere="true"/>
 <installation-check script="installationCheck()"/>
 <volume-check script="volumeCheck()"/>
 <script><![CDATA[${script}]]></script>
 <choices-outline><line choice="hypha"/></choices-outline>
 <choice id="hypha" visible="false"><pkg-ref id="${xml(componentId)}"/></choice>
 <pkg-ref id="${xml(componentId)}" version="${xml(version)}" installKBytes="${minimumKB}" auth="Root">${xml(packageFile)}</pkg-ref>
</installer-gui-script>
`;
 const strings=Object.fromEntries(Object.entries(messages).map(([locale,m])=>[locale,Object.entries(m).map(([k,v])=>`${JSON.stringify('hypha.'+k)} = ${JSON.stringify(v)};`).join('\n')+'\n']));
 return {distribution,strings,script};
}
