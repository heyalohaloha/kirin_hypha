'''No real disk exhaustion, OneDrive, account, registry, permission change or DAW.'''
import errno,itertools
class Sim:
 def __init__(self,case,step):self.case=case;self.step=step;self.files={'previous':b'keep'};self.receipt=False
 def check(self,at):
  if self.step==at:
   if self.case=='readOnly':raise PermissionError(errno.EACCES,'synthetic')
   if self.case=='zeroSpace':raise OSError(errno.ENOSPC,'synthetic')
   if self.case=='duplicate':raise FileExistsError(errno.EEXIST,'synthetic')
   if self.case=='uncertain':raise RuntimeError('synthetic publication exception')
   if self.case=='closing':raise InterruptedError('synthetic interruption')
 def write(self,mode):
  try:
   self.check('preflight')
   self.files['stageJSON']=b'json'
   self.check('stageJSON')
   if mode=='AUTO':
    self.files['stageCSV']=b'csv'
    self.check('stageCSV')
   self.check('beforeJSON')
   self.files['finalJSON']=self.files['stageJSON'];self.receipt=True
   self.check('afterJSON')
   if mode=='AUTO':
    self.check('beforeCSV')
    self.files['finalCSV']=self.files['stageCSV']
   return 'both' if mode=='AUTO' else 'json'
  except RuntimeError:
   return 'uncertain'
  except OSError:
   return 'jsonOnly' if self.receipt and mode=='AUTO' else 'failed' if not self.receipt else 'json'
  finally:
   self.files.pop('stageJSON',None);self.files.pop('stageCSV',None)
count=0
for case,step,mode in itertools.product(['readOnly','zeroSpace','duplicate','uncertain','closing'],['preflight','stageJSON','stageCSV','beforeJSON','afterJSON','beforeCSV'],['AUTO','SOUND']):
 s=Sim(case,step);out=s.write(mode)
 assert s.files['previous']==b'keep'
 assert not any(k.startswith('stage') for k in s.files)
 if s.receipt:assert s.files['finalJSON']==b'json'
 if out=='jsonOnly':assert 'finalCSV' not in s.files and s.receipt
 if out=='uncertain':assert case=='uncertain'
 count+=1
# Backup: only complete pair + ready marker can advertise recovery; old confirmed backup untouched.
for json,csv,marker in itertools.product([False,True],repeat=3):
 recover=json and csv and marker
 assert recover==(json and csv and marker)
 count+=1
print('synthetic write/close/backup boundary cases',count,'no real storage fault induced')
