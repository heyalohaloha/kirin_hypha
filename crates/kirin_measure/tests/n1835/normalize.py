"""Materialize common TSV with original-row tracking; unavailable truth remains explicit.
No native execution and no inferred tolerance. Each input may be supplied independently.
"""
import csv,sys
from pathlib import Path
header='rate recipe level noise metric truth tolerance state source source_row conditions unit qualification'.split()
out=csv.writer(sys.stdout,delimiter='\t',lineterminator='\n');out.writerow(header)
for spec in sys.argv[1:]:
    family,path=spec.split('=',1);path=Path(path)
    count=0
    for idx,r in enumerate(csv.DictReader(open(path),delimiter='\t'),2):
        rate=r['rate'];recipe='';level='';noise='';metric='';truth='';tol='';state='';conditions='';unit='';qualification=''
        if family.startswith('1826'):
            recipe=r['recipe'];level=r['level'];noise=r.get('kind',family.split(':')[-1] if ':' in family and family.split(':')[-1].startswith('-') else 'none')
            metric='H'+r.get('harmonic',r.get('harmonics',''));truth=r.get('true_dbc',r.get('truth_dbc',''))
            state=r.get('new_state',r.get('state',''));tol='0.1' if state=='value' and truth else ''
            conditions='frequency='+r.get('freq',r.get('frequency',''))+';delay='+r.get('actual_delay_samples','')
            unit='dBc';qualification='independent qualification; values withheld when unresolved'
        elif family=='1827':
            recipe=r['scenario'];metric=r['family'];truth=r['expected_value_or_upper_dbfs'];tol=r['tolerance_db'];state=r['state'];unit=r['outcome_unit'];conditions='take='+r['take']+';id='+r['id'];qualification=r['why']
        elif family=='1828':
            recipe=r['case'];metric='SMPTE_temporal';state={'within_motion':'moved','between_take_motion':'between_take_varying','AM_depth_static_or_PM_only':'static_no_false_moved'}[r['static_or_moving']]
            if recipe=='release100ms':state='settled_single'
            level='0.25/0.0625';noise='-70dBFS' if recipe.startswith('hum') else 'none';conditions='phase='+r['phase']+';take='+r['take'];qualification='physical state; full independent estimated depth is not scalar product truth'
        elif family=='1828:holdout':
            recipe=r['case'];metric='SMPTE_temporal';state='moved' if recipe.startswith('move_') else 'static_no_false_moved';level=r['level_shift_dB'];noise=recipe.split('_')[-1] if recipe.startswith('white_') else 'none';conditions='phase='+r['phase']+';take='+r['take'];qualification='last 450ms independent expected physical state; actual guard '+r['state']
        elif family=='1829':
            recipe=r['case'];metric=r['quantity'];truth=r['value'];tol=r['tolerance'];state=r['state'];unit=r['unit'];conditions='channel='+r['channel']+';low='+r['low']+';high='+r['high'];qualification=r['condition']
        elif family=='1830':
            recipe=r['recipe'];level=r['level'];metric=r['family']+':'+r['harmonic_or_metric'];unit=r['unit'];state=r['state'];conditions='frequency='+r['freq']+';oversample='+r['oversample']+';dense='+r['dense_unaliased']+';sampled='+r['sampled_folded'];qualification=r['product_expected_semantics'];truth=r['sampled_folded']
        elif family=='1831':
            recipe=r['case'];metric=r['metric'];truth=r['value'];unit=r['unit'];state=r['state'];conditions='frequency='+r['hz']+';context='+r['context'];qualification=r['qualification']
        elif family=='1832':
            recipe=r['fixture'];metric=r['metric'];truth=r['expected'];unit=r['unit'];state=r['state'];conditions='block='+r['block']+';second='+r['second']+';role='+r['role']+';pcm_sha='+r['pcm_sha'];qualification='normative or separate finite-file model; tolerance not imported indiscriminately'
        elif family=='1827:detuned':
            recipe=r['case'];metric='stationarity';state=r['expected'];conditions='frequency='+r['frequency']+';harmonics='+r['harmonics']+';take='+r['take'];qualification='stationarity (R4 adopted, product native pending)'
        elif family=='1830:fold':
            recipe=r['recipe'];level=r['level'];metric='FOLD:H'+r['order'];truth=r['value_dbc'];tol='0.1' if truth else '';state=r['state'];conditions='frequency='+r['frequency']+';fold_hz='+r['fold_hz']+';before='+r['before_frames']+';body='+r['body_frames']+';after='+r['after_frames'];unit='dBc';qualification='independent one-second tone; actual product not run'
        elif family=='1832:independent':
            recipe=r['recipe'];metric=r['metric'];truth=r['value'];tol='1e-7' if truth else '';state='independent_cross_check' if truth else 'undefined';conditions='role='+r['role']+';second='+r['second']+';pcm_sha='+r['pcm_sha'];unit='LUFS' if metric=='MAX_M10' else 'dBTP';qualification='independent Rust versus Python only, not a product pass'
        else:raise ValueError(family)
        out.writerow([rate,recipe,level,noise,metric,truth,tol,state,path.name,idx,conditions,unit,qualification]);count+=1
    print(f'{family} {path.name}: {count}',file=sys.stderr)
