'''Static manifest and synthetic scope model only. Does not execute an installer or delete live files.'''
import json,re,sys
from pathlib import Path
r=Path(sys.argv[1]);m=json.loads((r/'config/hypha_macos_ship_bundles.json').read_text());a=json.loads((r/'config/hypha_macos_aax_bundles.json').read_text());helper=(r/'scripts/ls_release/pkg_app_helper.mjs').read_text();win=(r/'scripts/windows/kirin-hypha-installer.iss').read_text()
payload=[x['install_relative'] for x in m['bundles']]
aax=[x['install_relative'] for x in a['bundles']]
assert len(payload)==4 and len(aax)==2
assert "Library/Application Support/Kirin Hypha/APP/HyphaAppHelper.app" in helper
assert not re.search(r'^\[UninstallDelete\]',win,re.M)
files=win.split('[Files]',1)[1].split('[CustomMessages]',1)[0]
assert files.count('DestDir:')==5
# Entries are fictional labels, not real file paths.
protected={'project','result','csv','backup','settings','volume-recovery','installer-recovery','other-user','extra-scan'}
checks=0
for scope in ['mac-standard','mac-aax','win-current','win-all','win-combined']:
 owned={'AU-PRE','AU-POST','VST3-PRE','VST3-POST','APP-helper','Legal'} if scope.startswith('mac') else {'VST3-PRE','VST3-POST','Legal','uninstaller'}
 if scope in ['mac-aax','win-combined']:owned|={'AAX-PRE','AAX-POST'}
 fixture=owned|protected|{'unrelated-plugin'}
 after=fixture-owned
 assert protected<=after and 'unrelated-plugin' in after
 checks+=1
print('manifest AU/VST3',len(payload),'optional AAX',len(aax),'Windows file declarations',files.count('DestDir:'),'hypothetical owned-scope checks',checks,'actual uninstall not executed')
