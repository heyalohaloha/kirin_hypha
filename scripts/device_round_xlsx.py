"""Convert the release worksheet to planner JSON without touching the workbook."""
import hashlib, json, re, sys, zipfile, xml.etree.ElementTree as ET
from pathlib import Path
ns={'m':'http://schemas.openxmlformats.org/spreadsheetml/2006/main'}
p=Path(sys.argv[1])
with zipfile.ZipFile(p) as z:
    sheet=ET.fromstring(z.read('xl/worksheets/sheet1.xml'))
    shared=[]
    if 'xl/sharedStrings.xml' in z.namelist():
        shared=[''.join(t.text or '' for t in si.findall('.//m:t',ns)) for si in ET.fromstring(z.read('xl/sharedStrings.xml')).findall('m:si',ns)]
    def value(c):
        if c.get('t')=='inlineStr': return ''.join(t.text or '' for t in c.findall('.//m:t',ns))
        v=c.findtext('m:v','',ns)
        return shared[int(v)] if c.get('t')=='s' and v else v
    rows=[]
    for r in sheet.findall('m:sheetData/m:row',ns):
        n=int(r.get('r'))
        if n<11: continue
        v={re.sub(r'\d+','',c.get('r')):value(c) for c in r.findall('m:c',ns)}
        if v.get('D'):
            rows.append(dict(row=n,priority=v.get('A',''),kind=v.get('B',''),area=v.get('C',''),id=v['D'],target=v.get('E',''),condition=v.get('F',''),owner=v.get('G',''),status=v.get('H',''),version=v.get('I',''),next=v.get('K','')))
print(json.dumps(dict(sourceSha256=hashlib.sha256(p.read_bytes()).hexdigest(),rows=rows),ensure_ascii=False,indent=2))
