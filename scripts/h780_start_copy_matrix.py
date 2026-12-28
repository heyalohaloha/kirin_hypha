"""Source-only named-font model, not a live JUCE layout/render test. TEST ONLY."""
import pathlib,re,csv,sys,glob,math
from PIL import ImageFont
root=pathlib.Path(__file__).resolve().parent.parent
src=root/'juce_shell/src';s=(src/'measure/MeasureLayout.h').read_text()
compact=s.split('static juce::String compactBlockText')[1].split('static juce::String startBlockText')[0]
short=s.split('static juce::String startBlockText')[1].split('static juce::String autoInventoryBlockText')[0]
mapping={}
for section in (compact,short):
    for keys,value in re.findall(r'if \(([^\n]+)\)\s*return "((?:\\.|[^"\\])*)";',section):
        for key in re.findall(r'"(BLOCKED [^"]+)"',keys):mapping[key]=value
mapping.update({'BLOCKED STOPPED HOST NOT LISTED':'No stopped test for this DAW/format.\\nPlay for SOUND. For apps, try APP.',
                'BLOCKED DAW PROCESSING STOPPED':'DAW processing has stopped.\\nBring the DAW window to the front.',
                'unknown/default':'Preparing stopped measurement.\\nKeep playback stopped.',
                'eligible, not mature':'Confirmation is not ready.\\nWait with playback stopped.',
                'direct SIGNAL, selected plan':'A SIGNAL plan is selected.\\nUse its measurement control.',
                'planned SIGNAL, no plan':'SIGNAL plan not selected.\\nSelect the measurement plan.'})
ja={}
for p in src.glob('HyphaJapanese*.cpp'):
    for a,b in re.findall(r'\{\s*"((?:\\.|[^"\\])*)"\s*,\s*u8"((?:\\.|[^"\\])*)"',p.read_text()):ja[a]=b
# Font files are OS fallback choices in the fixed source. No UI or embedded licensed font is accessed.
mono='/System/Library/Fonts/SFNSMono.ttf'
label='/System/Library/Fonts/SFNS.ttf'
native=glob.glob('/System/Library/Fonts/*W3*')[0]
cache={}
def font(f,n):
    if (f,n) not in cache:cache[f,n]=ImageFont.truetype(f,n)
    return cache[f,n]
def modelwidth(phrase,lang,size,flat=False):
    parts=phrase.split('\\n')
    assert len(parts)==2,phrase
    if flat:parts=['  '.join(parts)]
    faces=[native] if lang=='JA' else [mono,label]
    return math.ceil(max(font(f,size).getlength(t) for t in parts for f in faces))+1
widths={}
for w,h,margin,action in [(300,200,4,11),(600,400,10,15),(900,600,14,18)]:
    # Compact strip: body w-2margin, reduced(6). Wide notice:
    # full-width row w-2margin; statusButton reduced(1,2), painter reduced(3,1),
    # with worst optional chain reserved (actual source "LOAD 100%/100%" +12).
    chain=math.ceil(font(mono,action).getlength('LOAD 100%/100%'))+12 if w>300 else 0
    widths[w]=w-2*margin-(12 if w==300 else 8)-chain
out=pathlib.Path(sys.argv[1])
rows=0;maxm={300:0,600:0,900:0,'hover900':0}; failures=[]
with out.open('w',newline='') as f:
    wr=csv.writer(f,delimiter='\t',lineterminator='\n')
    wr.writerow(['condition','lang','press reason','hover reason','AX title/description','300width','300budget','600width','600budget','900width','900budget','900footerFlat','900footerBudget','model'])
    for k,en in sorted(mapping.items()):
        for lang,phrase in [('EN',en),('JA',ja[en])]:
            lengths=[modelwidth(phrase,lang,fs) for fs in (11,15,18)]
            hover=modelwidth(phrase,lang,14,True)
            ok=all(n<=widths[w] for w,n in zip((300,600,900),lengths)) and hover<=900-2*14-16
            if not ok:failures.append((k,lang,lengths,hover))
            for w,n in zip((300,600,900),lengths):maxm[w]=max(maxm[w],n)
            maxm['hover900']=max(maxm['hover900'],hover)
            wr.writerow([k,lang,phrase,phrase,phrase,*sum(([n,widths[w]] for w,n in zip((300,600,900),lengths)),[]),hover,856,'fit' if ok else 'over'])
            rows+=1
print('conditions',len(mapping),'language rows',rows,'presentation events x3',rows*3,'budgets',widths,'max',maxm,'failures',len(failures))
for x in failures:print('OVER',x)
assert not failures
