#!/usr/bin/env python3
import sys,csv,pathlib,collections,re
old,fit,out,root=map(pathlib.Path,sys.argv[1:5])
cat=(root/"juce_shell/src/HyphaJapaneseNotices.cpp").read_text()
newkeys={m[1]:(m[2],cat[:m.start()].count("\n")+1) for m in re.finditer(r'\{\s*"([^"]+)",\s*u8"([^"]+)"\s*\}',cat)}
updates={
 "Capture was not prepared.":"Image not ready. MENU: Save measurement image (PNG only).",
 "Capture was not saved.":"Image not saved. Save again to another folder.",
 "Capture folder is unavailable.":"Folder unavailable. Save again to another folder.",
 "Capture could not replace the file.":"File not replaced. Save again with another name.",
 "Work connection changed;":"Work connection changed. Not attached; save from MENU.",
 "Connected Work is no longer available.":"Work unavailable. Not attached; save from MENU.",
 "Work could not be updated.":"Not attached to Work. Save it from MENU instead.",
 "Capture was not attached.":"Not attached to Work. Save it from MENU instead.",
 "A span was not changed.":"A span unchanged. Open A span again.",
 "Version selection was not changed.":"Version unchanged. Open V Version again.",
 "CHECK SET selection was not changed.":"CHECK SET unchanged. Open CHECK SET again.",
 "Check selection was not changed.":"Check unchanged. Open Check again.",
 "Reference selection was not changed.":"Reference unchanged. Open B Source again.",
 "Cue selection was not changed.":"Cue unchanged. Open Cue again.",
}
src=list(csv.DictReader(old.open(),delimiter='\t'));fitrows=list(csv.DictReader(fit.open(),delimiter='\t'))
counts=collections.Counter()
fields=['row_kind','classification','needed_evidence']+list(src[0])+list(fitrows[0])
with out.open('w',newline='') as f:
 w=csv.DictWriter(f,fields,delimiter='\t',lineterminator='\n');w.writeheader()
 for row in src:
  status=row['state']
  if status.startswith('FIXED'):category='CONFIRMED_GAP';needed='fixed source row; supported-size/native same candidate capture still required'
  elif status=='INFO_ACK':category='NO_ACTION_NEEDED';needed='informational receipt or running state; native not claimed'
  elif status in ('ORDER','AX','DEDUP'):category='MECHANISM';needed='same-candidate real device, including simultaneous two notices and actual VoiceOver/Narrator'
  else:
   category='UNCONFIRMED'
   if status=='CALL_SITE':needed='exact producer result/code at '+row['source_file_line']+'; current view/disabled control ID and language; verify displayed reason and next control'
   elif row['source_file_line']:needed='invoking state/producer branch at '+row['source_file_line']+'; rendered control label/status and reason in same candidate'
   else:needed='actual producer of dictionary key '+row['catalog_file_line']+'; current screen/control ID; distinguish dormant/label/informational'
  for prefix,key in updates.items():
   if row['EN_after'].startswith(prefix):
    ja,line=newkeys[key];row['EN_after']=key;row['JA_after']=ja;row['after_file_line']='juce_shell/src/HyphaJapaneseNotices.cpp:'+str(line);break
  counts[category]+=1;w.writerow(dict(row_kind='SOURCE',classification=category,needed_evidence=needed,**row))
 for row in fitrows:w.writerow(dict(row_kind='FIT_PROXY',classification='PROXY_PASS',needed_evidence='actual JUCE font on Mac/Windows; same logical size, screenshot and AX',**row))
print(dict(counts),'fit proxies',len(fitrows),'min ink px',min(int(row['min_proxy_ink_height_px']) for row in fitrows))
