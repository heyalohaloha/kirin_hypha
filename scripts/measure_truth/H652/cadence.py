import csv,sys,math
r=[]
for n in (1,8,32,64):
 for hz in (10,30):
  for rate in (44100,48000,96000,192000):
   # 16KiB max wire, not actual size; 8192-point FFT model only, per source per frame if full recompute.
   r.append((n,hz,rate,n*hz*16384,n*hz*256*4,n*hz*8192*13,n*hz*4096,rate/hz))
with open(sys.argv[1],'w') as f:
 w=csv.writer(f,delimiter='\t');w.writerow(('sources','hz','rate','wire_max_bytes_per_s','raw_float_spectrum_min_bytes_per_s','fft_radix2_work_units_per_s','window_sample_reads_per_s','hop_samples'));w.writerows(r)
print(len(r),'capacity bounds, not CPU timings')
