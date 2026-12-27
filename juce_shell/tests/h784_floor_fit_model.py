"""Synthetic glyph width sensitivity, not actual JUCE or Windows rendering."""
from h784_text_fit_model import length,rail
cases=[(300,200),(600,400),(900,600),(300,200)]
texts=[('−132.4 dB 以下（測れる限界）','−132.4 dB 以下','THD 測定限界'),('≤ −132.4 dB (limit)','≤ −132.4 dB','THD limit')]
old_overflow=0
for w,h in cases:
    size=15 if w>=900 else 12
    head=14 if w>=900 else 12
    room=rail(w)-14
    for old,bound,heading in texts:
        for factor in (1.0,1.15):
            old_overflow+=length(old,size)*factor>room
            assert length(bound,size)*factor<=room
            assert length(heading,head)*factor<=room
            assert length('≤ 384.0 kHz',head)*factor<=room
print(f'16 cases; old overflow {old_overflow}; split bound/heading/frequency fit 16/16; proxy only')
from h784_text_fit_model import rows,signal
texts=('Check app playback, volume and audio permission. Compare menu: Choose another app.',
       'The selected app audio is not confirmed. Check playback and volume, or choose another app from Compare menu.')
for text in texts:
    for f in (1.0,1.15):
        assert rows(text,294,15,f)*15*1.32>48
        assert rows(text,294,12,f)*12*1.32<=48
print('APP synthetic pane294x48: old 15px over height4/4; new 12px fit4/4; smaller actual pane may still need full help')
long='Mac output buffer verified. Studio Pro processing size while stopped is unverified.\nAudio Setup: check Device Buffer Size, not Dropout Protection. That setting alone does not confirm stopped processing.'
for f in (1.0,1.15):
    width=signal(600,220); height=220-66
    required=rows(long,width,12,f)*12*1.32
    assert required>height-105 and required<=height-2
print('SIGNAL synthetic panel600x220: optional chart reserve too small 2/2, full prose room fits2/2 (proxy)')
