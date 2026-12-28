"""Exact key rule projection of old/new source; no product/GUI launch."""
import pathlib,sys,itertools
root=pathlib.Path(sys.argv[1]); s=(root/'juce_shell/src/HyphaReferenceSelection.cpp').read_text()
qualified='option.id.length()' in s and 'option.revisionId' in s
def key(id,rev):return f'{len(id)}:{id}{rev}' if qualified else id
assert key('song','rev1')!=key('song','rev2'), 'same ID old revision can select replacement row'
for id,rev,id2,rev2 in itertools.product(['a','ab','a:b','abc'],['','x','x:y'],['a','ab','a:b','abc'],['','x','x:y']):
 assert (key(id,rev)==key(id2,rev2))==((id,rev)==(id2,rev2))
print('same-ID replacement rejects old key, 144 pair tests pass (projected rule)')
