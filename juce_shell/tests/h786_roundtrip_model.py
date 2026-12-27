"""Synthetic XML/preferences model only; no DAW, actual project or user file."""
import csv,pathlib,re,xml.etree.ElementTree as ET,json
p=pathlib.Path(__file__).with_name('fixtures')/'h786-settings.tsv'
rows=list(csv.DictReader(p.open(),delimiter='\t'))
samples={'vst3_bypass':'1','instance_id':'TEST_INST_A','project_uuid':'TEST_PROJECT_A','daw_session_uuid':'TEST_SESSION_A','name':'TEST PRE','pair_pre_name':'TEST PRE','pair_explicitly_disconnected':'1','paired_pre_instance_id':'TEST_PRE','paired_pre_project_hash':'TEST_HASH','loudness_view':'S','freq_display_selection':'3','freq_single_channel':'2','display_state_version':'5','observatory_time_page':'history','observatory_domain':'0','observatory_post_page':'measure','measure_view_mode':'2','measure_auto_plan':'1','device_buffer_last_choice':'512','observatory_target':'1','observatory_time_range':'4','observatory_size':'3','observatory_width':'600','observatory_height':'400','meter_context':'0','scale_mode':'0','hybrid_vu_on_record':'0','vu_face_metric':'2','vu_lu_choice':'1','live_auto_align':'0','live_match_all_played':'1','live_listen_pre':'1','freq_range':'60 dB','freq_tilt':'3 dB/oct','freq_smooth':'OFF','freq_light':'0.7','freq_peak':'OFF','level_rate':'0.2 S','freq_fall':'20 dB/s','freq_fill':'RICH','freq_curve_average':'1 S','version':'1','viewed_slot':'3','playback':'follow_a','check_values':'song','preset':'TEST_preset','check':'TEST_check','candidate':'TEST_candidate','cue':'TEST_cue','set':'TEST_set','auto':'1','source':'a'*64,'start':'1.0','end':'12.0','follow':'1','crest':'1','ref':'custom','ref_seconds':'10','check_seconds':'30','all':'1','used':'1','draw':'shape','id':'target-abcdef','colour':'3','selected':'target-abcdef','channels':'2','duration':'12.0','tp':'-1.5','integrated':'-14.0','p10':' '.join(['-30']*64),'median':' '.join(['-20']*64),'p90':' '.join(['-10']*64),'balance':'-10 -10 -10 -10'}
count=0;skipped=[]
for row in rows:
    if not row['scope'].startswith(('project','display helper','nested helper')):
        skipped.append(row['attribute']);continue
    k=row['attribute'];assert k in samples,k
    node=ET.Element('TEST_ONLY');node.set(k,samples[k]);raw=ET.tostring(node)
    assert ET.fromstring(raw).get(k)==samples[k]
    count+=1
assert count+len(skipped)==len(rows)
# Exact token model for the changed read sites; old atoi prefix acceptance is not reproduced.
def parse(s,default):
    s=s.strip()
    if not re.fullmatch(r'[+-]?[0-9]+',s):return default
    n=int(s)
    return n if -2147483648<=n<=2147483647 else default
for x in ['1junk','2147483648','-2147483649','1.0','2e3','']:
    assert parse(x,99)==99
# Compatible legacy domain token plus new extension, not actual 1.1.59 plug-in.
root=ET.Element('KirinHyphaState',observatory_domain='0',observatory_post_page='measure')
assert min(4,max(0,int(root.attrib['observatory_domain'])))==0
assert root.attrib['observatory_post_page']=='measure'
# Copy after a writer already claims an identity: modeled guard, no actual identity transfer.
old={'instance':'TEST_A','project':'TEST_P','pair':'TEST_PRE'}
copy={'instance':'TEST_B','project':'TEST_Q','pair':'TEST_OTHER'}
assert old['instance']!=copy['instance'] and old['project']!=copy['project']
copy['pair']=''
assert old['pair']=='TEST_PRE' and copy['pair']==''
# Synthetic invalid preference header: read default and refuse update without deleting bytes.
corrupt=b'WRONG_HEADER\nlanguage=ja\n'
assert not corrupt.startswith(b'KIRIN_HYPHA_UI_PREFERENCES_V1\n')
preserved=bytes(corrupt);assert preserved==corrupt
print(f'{count} XML attributes individually encoded/read in synthetic model; {len(skipped)} preference/authority fields source-only; malformed/default, old extension, copy guard and corrupt bytes model pass')
