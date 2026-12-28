#!/usr/bin/env python3
"""Source-only font proxy; no native UI, capture, or Windows access."""
import csv,re,sys,math,pathlib
from PIL import ImageFont
r=pathlib.Path(sys.argv[1]);dst=pathlib.Path(sys.argv[2])
font='/System/Library/Fonts/Supplemental/Arial Unicode.ttf'
cache={}
def width(text,size):
 if size not in cache:cache[size]=ImageFont.truetype(font,size)
 return cache[size].getlength(text)
def lines(text,room,size,factor):
 # wrap EN words; JP codepoint units + conservative punctuation attachment
 if re.search('[\u3040-\u9fff]',text):
  units=re.findall(r'[\u3040-\u9fff]|[^\s\u3040-\u9fff]+|\s+',text)
 else:units=re.findall(r'\S+\s*',text)
 out=[];line=''
 for u in units:
  if line and width((line+u).rstrip(),size)*factor>room:
   out.append(line.rstrip());line=u.lstrip()
  else:line+=u
  if width(line.rstrip(),size)*factor>room:
   while width(line.rstrip(),size)*factor>room:
    cut=max(1,len(line)-1)
    while cut>1 and width(line[:cut].rstrip(),size)*factor>room:cut-=1
    out.append(line[:cut].rstrip());line=line[cut:].lstrip()
 out.append(line.rstrip())
 # Source Japanese breaker does not open a line with punctuation, and prefers
 # shifting a whole clause to remove a very short final fragment where it fits.
 closing='。、！？）】」』，．'
 for i in range(1,len(out)):
  if out[i] and out[i][0] in closing and out[i-1]:
   out[i]=out[i-1][-1]+out[i];out[i-1]=out[i-1][:-1]
 if len(out)>1 and re.search('[\u3040-\u9fff]',text) and width(out[-1],size)*factor<room*.3:
  prev=out[-2]
  for idx in range(len(prev)-1,0,-1):
   if prev[idx-1] in '。、！？' and width(prev[idx:]+out[-1],size)*factor<=room:
    out[-2]=prev[:idx];out[-1]=prev[idx:]+out[-1];break
 return out
h=(r/'juce_shell/src/HyphaFooterNoticeFont.h').read_text();c=(r/'juce_shell/src/HyphaJapaneseNotices.cpp').read_text()
keys=re.findall(r'"([^"]+)"',h[h.index('inline bool isRecoveryNotice'):h.index('inline bool needsTwoLineNotice')])
pairs=dict(re.findall(r'\{\s*"([^"]+)",\s*u8"([^"]+)"\s*\}',c))
assert len(keys)==13
rows=[];minimum=100
for i,en in enumerate(keys,1):
 for lang,text in [('EN',en),('JA',pairs[en])]:
  for w,hgt,cap in [(300,200,3),(450,300,2),(900,600,2)]:
   # Actual full-width ordinary footer/strip uses 12 px inset. Additional 8 px
   # sensitivity for edge/border differences; no action button in these notices.
   room=w-20
   for variant,factor in [('Mac Arial Unicode proxy',1.),('Windows width +15% sensitivity only',1.15)]:
    # source noticeBody action and noticeCompact legend both >=14;
    # at 900 action 18 / compact16; choose as source for a width exceeding one row.
    size=(18 if w==900 else 14)
    if width(text,size)*factor>room:size=(16 if w==900 else 14)
    wrapped=lines(text,room,size,factor)
    while len(wrapped)>cap and size>14:
     size-=1;wrapped=lines(text,room,size,factor)
    needed=math.ceil(size*(len(wrapped)+(len(wrapped)-1)*.2))
    frame=math.ceil(size*(cap+(cap-1)*.2))
    overflow=max(0,len(wrapped)-cap,needed-frame)
    measured=max(width(x,size)*factor for x in wrapped)
    assert overflow==0 and measured<=room+.01,(i,lang,w,variant,size,wrapped,measured,room)
    minimum=min(minimum,size)
    ink=min((cache[size].getbbox(line)[3]-cache[size].getbbox(line)[1] for line in wrapped if line.strip()),default=0)
    rows.append([i,en,lang,w,hgt,variant,room,size,ink,cap,len(wrapped),round(measured,2),needed,frame,overflow,' | '.join(wrapped)])
with dst.open('w',newline='') as f:
 w=csv.writer(f,delimiter='\t',lineterminator='\n');w.writerow(['ID','EN_key','lang','logical_w','logical_h','model','usable_w_px','font_height_px','min_proxy_ink_height_px','max_rows','actual_proxy_rows','max_line_px','needed_text_px','max_text_px','overflow_px_or_rows','proxy_visual_lines']);w.writerows(rows)
print(len(rows),'proxy rows; overflow 0; minimum font height',minimum,'px; not native rendering')
