"""Review-only width model. Arial Unicode is a local proxy, not JUCE native font.
Windows width factor is sensitivity only; actual DirectWrite/OS fonts not measured.
"""
import csv,sys,re,math,pathlib
from PIL import ImageFont
FONT='/System/Library/Fonts/Supplemental/Arial Unicode.ttf'
cache={}
def length(text,size):
    size=int(size)
    if size not in cache:cache[size]=ImageFont.truetype(FONT,size)
    return cache[size].getlength(text)
def rail(w): return max(112,min(162,(w-12)*17//100))
def signal(w,h):
    r=rail(w);main=w-12-r-6
    return (main+max(0,r-116)-min(124,main//2) if main>=250 and h-66>=144 else w-12)-36
def rows(text,w,size,factor):
    count=0
    for line in text.splitlines() or ['']:
        if not line:count+=1;continue
        current='';count+=1
        # Conservative word segmentation; Japanese characters can wrap independently.
        units=re.findall(r'[\u3040-\u9fff]|[^\s\u3040-\u9fff]+|\s+',line)
        for unit in units:
            if current and length(current+unit,size)*factor>w:
                count+=1;current=unit.lstrip()
            else:current+=unit
            if length(current,size)*factor>w:
                count+=max(0,math.ceil(length(current,size)*factor/w)-1)
                current=current[-1:]
    return count
def frame(row,w,h):
    file=row['file']; v=row['literal']
    if file.endswith(('MeasureLayout.h','DeviceBufferPrompt.h')):return signal(w,h),2,12 if w<=600 else 14,'SIGNAL planPlot/reduced18, source-dependent body/optional family'
    if 'AutoEndCopy' in file:return max(40,w-12-rail(w)-6),2,12 if w<=600 else 14,'AUTO prose candidate: main width, actual height unconfirmed'
    if 'AutoInventory' in file or 'ResultInventory' in file:return rail(w)-14,1,12 if w<=600 else 15,'AUTO card rail-14; 1 line readout candidate'
    if 'ReferenceAppEntryPaint' in file:return w-6,2,15 if w<520 else (16 if w<720 else 19),'APP paint area upper-bound, exact pane height unconfirmed'
    if 'HyphaJapaneseMeasureStops' in file:return signal(w,h),2,12 if w<=600 else 14,'translation dictionary: SIGNAL proxy, actual callsite dependent'
    return max(40,w-48),2,12 if w<=600 else 15,'generic text upper-bound proxy (actual slot unconfirmed)'
def kind(row):
    v=row['literal'];file=row['file']
    if row.get('adoption','').startswith('途中'):return 'intermediate proposal, not adopted: no fit judgment'
    if file.endswith('.md'):return 'document text: no product pane geometry'
    if file.startswith('scripts/'):return 'operator/installer script text: no product pane geometry'
    if file.endswith('.rs'):return 'data/reason or internal: UI route not established'
    if re.fullmatch(r'[A-Z0-9_.:/ -]+',v) and not re.search('[a-z]',v):return 'status/key or fixed label; displayed route separate'
    if file.endswith('.iss') or 'pkg_distribution_checks' in file:return 'installer text: OS dialog geometry unconfirmed'
    if row['fixed_hits']:return 'fixed literal present; geometry model only'
    if row['job'] in ('H769','H768','H781','H783') and any(s in row['patch'] for s in ('PATHS-WRITE','NEW-CONTROLS-A11Y','REASON-FIELD15','LOCAL-REASON20','STALL-COPY','CSV-REASON')):return 'adopted later overlay; fixed literal absent'
    return 'candidate/interim literal absent from fixed; adoption/current wording unresolved'
def main():
    inp,out=map(pathlib.Path,sys.argv[1:3])
    rs=list(csv.DictReader(inp.open(),delimiter='\t'))
    fields=['job','patch','file','patch_line','fixed_hits','lang','literal','adoption','translation','pair_status','scope','frame_rule', '300x200','600x400','900x600','200pc_600x400_logical300x200','font_difference','full_text_access']
    with out.open('w',newline='') as fo:
        wr=csv.DictWriter(fo,fieldnames=fields,delimiter='\t',lineterminator='\n');wr.writeheader()
        for row in rs:
            text=row['literal'].replace('\\n','\n').replace('\\r','').replace('\\"','"')
            status=kind(row); result={k:row[k] for k in ('job','patch','file','patch_line','fixed_hits','literal')}
            result['lang']='JA' if re.search('[\u3040-\u9fff]',text) else 'EN/other'
            result['scope']=status
            for key in ('adoption','translation','pair_status'):result[key]=row.get(key,'')
            diffs=[]
            for j,(w,h,col) in enumerate([(300,200,'300x200'),(600,400,'600x400'),(900,600,'900x600'),(300,200,'200pc_600x400_logical300x200')]):
                width,limit,size,rule=frame(row,w,h);result['frame_rule']=rule
                if status.startswith(('data/','status/key','installer','intermediate','document','operator/installer')):
                    result[col]='UNMODELLED: '+status.split(':')[0];continue
                mac=rows(text,width,size,1.0);win=rows(text,width,size,1.15)
                m=mac<=limit;q=win<=limit;diffs.append(m!=q)
                result[col]=f'{width}px/{limit}rows/{size}px; proxy rows M{mac}/W{win}; '+('RED' if not(m and q) else 'OK-proxy')
            result['font_difference']='sensitivity crossing' if any(diffs) else 'no crossing in model; actual fonts not verified'
            result['full_text_access']='AUTO ResultSurface AX reading (where row presents reading)' if 'ResultInventory' in row['file'] or 'AutoInventory' in row['file'] else 'callsite full-text route not established in this literal index'
            wr.writerow(result)
    print('rows',len(rs))
if __name__=='__main__':main()
