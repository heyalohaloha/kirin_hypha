'''Independent fallback font model only; native JUCE rendering remains untested.'''
from PIL import ImageFont
import pathlib,glob,math,csv
src=pathlib.Path(__file__).resolve().parent.parent/'juce_shell/src/measure/AutoEndCopy.h'
s=src.read_text()
assert '測定に必要な確認が時間内に更新されなかったため、測定を止めました。' in s
assert 'Measurement stopped: a required check was not updated in time.' in s
fonts={'JA':[glob.glob('/System/Library/Fonts/*W3*')[0]],'EN':['/System/Library/Fonts/SFNS.ttf','/System/Library/Fonts/SFNSMono.ttf']}
texts={'JA':('確認が更新されず停止','測定に必要な確認が時間内に更新されなかったため、測定を止めました。',['「続きから測定」を押してください。','「続きから測定」が押せるまでお待ちください。','DAWを再生するか消音表示を押して出力を戻し、「続きから測定」を押してください。']),
'EN':('Check not updated','Measurement stopped: a required check was not updated in time.',['Press "Resume".','Wait until "Resume" can be pressed.','Play DAW or press mute notice, then press "Resume".'])}
def width(text,lang,size):return math.ceil(max(ImageFont.truetype(f,size).getlength(text) for f in fonts[lang]))
def wrap(text,lang,size,avail):
 tokens=list(text) if lang=='JA' else text.split(' ')
 sep='' if lang=='JA' else ' '
 rows=[]; state=''
 for token in tokens:
  nxt=sep.join([state,token]) if state else token
  if width(nxt,lang,size)>avail and state:rows.append(state);state=token
  else:state=nxt
 if state:rows.append(state)
 return rows
import sys
out=pathlib.Path(sys.argv[1])
with out.open('w',newline='') as f:
 w=csv.writer(f,delimiter='\t',lineterminator='\n');w.writerow(['preset','language','state','short_width','short_budget','full_max_width','full_budget','wrapped_rows','estimated_height','estimated_height_budget','model'])
 for preset,short_budget,full_budget,full_height,size in [(300,128,248,78,12),(900,400,824,130,15)]:
  for lang,(short,full,nexts) in texts.items():
   sw=width(short,lang,12)
   for state,nxt in zip(['ready','disabled','release-required'],nexts):
    rows=wrap(full,lang,size,full_budget)+wrap(nxt,lang,size,full_budget)
    mw=max(width(t,lang,size) for t in rows); height=len(rows)*(size+3)+4
    assert sw<=short_budget and mw<=full_budget and height<=full_height,(preset,lang,state,sw,mw,height)
    w.writerow([preset,lang,state,sw,short_budget,mw,full_budget,len(rows),height,full_height,'fit model only'])
print('12 model cases; source exact full/short copy; conservative assumed text-room widths/heights, not JUCE pixels')
