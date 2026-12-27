import sys
from pathlib import Path
r=Path(sys.argv[1]); en=(r/'docs/manual/what_it_measures.md').read_text()
jp=(r/'docs/manual/what_it_measures.ja.md').read_text()
help=(r/'juce_shell/src/HyphaObservatoryHistoryInteraction.cpp').read_text()
reset=(r/'juce_shell/src/HyphaDialog.h').read_text()
terms=['Loop wrap','Seek forward / backward','Stop then resume','Return to start','Bypass','10 s of musical silence','Sample rate / channel layout change','Start a Record','Reset Meter Session','same project position','not a claim that the entire song was played']
for term in terms:
 assert term in en,term
assert '実際に採用した標本' in jp and '曲全体を測ったという意味ではありません' in jp
assert 'since reset' in help
assert 'Starts a new Meter Session' in reset
assert 'playback-pass MAX' not in en
print('PASS 9 transport states + same-occurrence distinction + SONG/reset and PRE/POST scope')
