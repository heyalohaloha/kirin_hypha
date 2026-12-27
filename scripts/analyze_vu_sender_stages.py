"""Read one bounded sender trace; no consumer/presentation/arrival clock is merged."""
import json, statistics, sys
from collections import defaultdict

def summary(lines):
    groups = defaultdict(list)
    for line in lines:
        p = line.rstrip().split('\t')
        if not p or p[0] != 'vu_stages_v1': continue
        if len(p)!=10: raise ValueError('wrong stage fields')
        owner, fmt = p[1:3]
        seq, source, lap, seen, enc, io, end = map(int,p[3:])
        if not owner or not (0<source<=seen<=enc<=io<=end and 0<lap<=seen): raise ValueError('invalid clocks')
        groups[(owner,fmt)].append((seq,source,lap,seen,enc,io,end))
    result=[]
    for (owner,fmt), rows in groups.items():
        samples=defaultdict(list); seq_seen=set(); previous=None; unobserved_seq_between_commits=0
        for seq,source,lap,seen,enc,io,end in rows:
            if seq in seq_seen: raise ValueError('duplicate sequence in sender scope')
            seq_seen.add(seq)
            if previous:
                if source<=previous[0] or end<previous[1]: raise ValueError('nonmonotonic samples; split the run')
                if seq <= previous[2]: raise ValueError('nonmonotonic sequence; split the run')
                unobserved_seq_between_commits += seq - previous[2] - 1
                samples['source_interval'].append(source-previous[0]); samples['commit_interval'].append(end-previous[1])
            for stage,dt in [('worker_pick',seen-lap),('source_to_pick',seen-source),('eligibility',enc-seen),
                             ('encode',io-enc),('atomic',end-io),('callback_to_commit',end-source)]:
                samples[stage].append(dt)
            previous=(source,end,seq)
        span = rows[-1][-1] - rows[0][-1]
        # Rate within this observed span, not a complete wall-clock trial or acoustic latency.
        observed_rate = (len(rows) - 1) * 1e9 / span if span > 0 and len(rows) > 1 else None
        result.append({'owner':owner,'format':fmt,'distinct_commits':len(rows),
            'observed_commit_span_hz':observed_rate,
            'observed_commit_span_ms':span/1e6 if len(rows)>1 else None,
            'unobserved_sequence_values_between_commits':unobserved_seq_between_commits,
            'intervals_over_30_hz_budget':sum(value * 30 > 1_000_000_000 for value in samples.get('commit_interval', ())),
            'rate_window_edges_observed':False, 'clock_scope':'sender only; not a 30 Hz / 100 ms acceptance result',
            'max_and_median_ms':{k:[max(v)/1e6,statistics.median(v)/1e6] for k,v in samples.items()},
            'exactly_excluded':'consumer receive; pixel presentation; actual acoustic onset; skipped/failed commits'})
    return result
if __name__=='__main__':
    with open(sys.argv[1],encoding='utf-8') as src: print(json.dumps(summary(src),indent=2))
