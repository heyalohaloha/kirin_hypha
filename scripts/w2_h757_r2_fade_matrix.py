# TEST ONLY source arithmetic of the raised cosine for 0 dBFS constant input.
import math,csv,sys
RATES=(44100,48000,88200,96000,176400,192000);BLOCKS=(32,512,4096)
def run(blocks,enabled):
 rem=.02; prev=0.; maxinc=0.; maxamp=0.; count=0
 for rate,frames in blocks:
  for _ in range(frames):
   gain=(.5-.5*math.cos(math.pi*(.02-rem)/.02)) if enabled and rem>1e-12 else 1.
   maxinc=max(maxinc,gain-prev);maxamp=max(maxamp,gain);prev=gain;count+=1
   rem=max(0.,rem-1/rate)
   if enabled and rem<=1e-12 and gain==1.:return maxinc,maxamp,count
 return maxinc,maxamp,count
rows=[]
for r in RATES:
 for b in BLOCKS:
  blocks=[(r,b)]*(math.ceil(.02*r/b)+2)
  a=run(blocks,False);z=run(blocks,True);rows.append((r,r,b,*a,*z,z[0]<=.0018))
for a in RATES:
 for z in RATES:
  if a==z:continue
  for b in BLOCKS:
   # first part 10 ms, then rate changes at a callback boundary; include tiny blocks.
   start=math.ceil(.01*a); first=[(a,b)]*(start//b)
   if start%b:first.append((a,start%b))
   blocks=first+[(z,b)]*(math.ceil(.02*z/b)+2)
   old=run(blocks,False);new=run(blocks,True);rows.append((a,z,b,*old,*new,new[0]<=.0018))
with open(sys.argv[1],'w') as f:
 w=csv.writer(f,delimiter='\t',lineterminator='\n');w.writerow(('rate_before','rate_after','block','old_max_step','old_max_gain','old_samples','new_max_step','new_max_gain','new_samples','new_pass'));w.writerows(rows)
print('fixed rows',18,'rate-change rows',90,'total',len(rows),'old pass',sum(x[3]<=.0018 for x in rows),'new pass',sum(x[-1] for x in rows),'max new step',max(x[6] for x in rows),'max new gain',max(x[7] for x in rows))
assert all(x[-1] and x[7]<=1.0 for x in rows)
