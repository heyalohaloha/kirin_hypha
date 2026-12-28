from PIL import ImageFont
import glob,math
for lang,text in [('EN','JSON saved; no CSV. Save both with a new name.'),('EN','JSON copy saved; no CSV. Copy with a new name.'),('JA','JSON保存済み／CSV未保存。別名で再保存してください。'),('JA','JSON控え保存済み／CSV未保存。別名で再コピーしてください。')]:
 fonts=glob.glob('/System/Library/Fonts/*W3*')[:1] if lang=='JA' else ['/System/Library/Fonts/SFNS.ttf','/System/Library/Fonts/SFNSMono.ttf']
 for size in [12,14,16]:
  f=[ImageFont.truetype(x,size) for x in fonts];width=lambda t:math.ceil(max(g.getlength(t) for g in f))
  lines=[];line='';sep='' if lang=='JA' else ' '
  for tok in list(text) if lang=='JA' else text.split(' '):
   new=sep.join([line,tok]) if line else tok
   if width(new)>276 and line:lines.append(line);line=tok
   else:line=new
  if line:lines.append(line)
  ok=len(lines)<=2 and len(lines)*(size+3)<=39
  print(lang,size,len(lines),max(width(x) for x in lines),len(lines)*(size+3),ok)
  assert ok
