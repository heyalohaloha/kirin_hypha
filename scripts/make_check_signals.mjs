// Deterministic, offline, synthetic PCM only. No third-party module.
// Use a NEW directory; no existing file is overwritten.
import fs from 'node:fs';
import path from 'node:path';
import crypto from 'node:crypto';
const rate=48000, scale=8388608, amp=db=>10**(db/20);
const target=process.argv[2];
if (!target) throw Error('usage: node scripts/make_check_signals.mjs NEW_DIRECTORY');
fs.mkdirSync(target);
const frames=sec=>Math.round(sec*rate);
const sine=(n,hz=1000,db=-18,phase=0)=>amp(db)*Math.sin(2*Math.PI*hz*n/rate+phase);
let seed=18870001;
function random(){seed^=seed<<13;seed^=seed>>>17;seed^=seed<<5;return (seed>>>0)/4294967296;}
function pink(){
  // Equal expected power per octave (power per bin ∝ 1/f).
  // Deterministic conjugate spectrum; radix-2 inverse DFT via iterative butterflies.
  const n=65536,re=new Float64Array(n),im=new Float64Array(n);
  for(let k=Math.ceil(20*n/rate);k<=Math.floor(20000*n/rate);k++){
    const ph=2*Math.PI*random(),a=1/Math.sqrt(k);
    re[k]=a*Math.cos(ph);im[k]=a*Math.sin(ph);re[n-k]=re[k];im[n-k]=-im[k];
  }
  for(let i=1,j=0;i<n;i++){
    let b=n>>1;for(;j&b;b>>=1)j^=b;j^=b;
    if(i<j){[re[i],re[j]]=[re[j],re[i]];[im[i],im[j]]=[im[j],im[i]];}
  }
  for(let len=2;len<=n;len*=2){
    for(let j=0;j<len/2;j++){
      const ph=2*Math.PI*j/len,c=Math.cos(ph),s=Math.sin(ph);
      for(let i=j;i<n;i+=len){
        const k=i+len/2,a=re[k]*c-im[k]*s,b=re[k]*s+im[k]*c;
        re[k]=re[i]-a;im[k]=im[i]-b;re[i]+=a;im[i]+=b;
      }
    }
  }
  // The normalization below is from the two BS.1770 48 kHz K-weight stages,
  // evaluated over complete 400 ms blocks and relative gate. Same signal in L/R.
  const pcm=Float64Array.from({length:frames(12)},(_,i)=>re[i%n]/n);
  const rms=Math.sqrt(pcm.reduce((a,b)=>a+b*b,0)/pcm.length);
  for(let i=0;i<pcm.length;i++)pcm[i]*=.1/rms;
  const score=loudness(pcm);
  if(score===null)throw Error("pink calibration lacks gated blocks");
  const gain=amp(-20-score);
  return Float64Array.from(pcm,x=>x*gain);
}
function filter(x,b,a){
  let x1=0,x2=0,y1=0,y2=0;const y=new Float64Array(x.length);
  for(let i=0;i<x.length;i++){
    const v=b[0]*x[i]+b[1]*x1+b[2]*x2-a[0]*y1-a[1]*y2;
    y[i]=v;x2=x1;x1=x[i];y2=y1;y1=v;
  }
  return y;
}
function loudness(x){
  let y=filter(x,[1.53512485958697,-2.69169618940638,1.19839281085285],[-1.69065929318241,.73248077421585]);
  y=filter(y,[1,-2,1],[-1.99004745483398,.99007225036621]);
  const energies=[],win=frames(.4),step=frames(.1);
  for(let i=0;i+win<=y.length;i+=step){
    let e=0;for(let j=i;j<i+win;j++)e+=y[j]*y[j]*2;
    e/=win;if(e>0&&-.691+10*Math.log10(e)>=-70)energies.push(e);
  }
  if(!energies.length)return null;
  const g=energies.reduce((a,b)=>a+b,0)/energies.length/10;
  const passed=energies.filter(e=>e>=g);
  return -.691+10*Math.log10(passed.reduce((a,b)=>a+b,0)/passed.length);
}
function wav(name,count,signal){
  const bytes=Buffer.alloc(44+count*6);
  bytes.write('RIFF');bytes.writeUInt32LE(bytes.length-8,4);bytes.write('WAVEfmt ',8);
  bytes.writeUInt32LE(16,16);bytes.writeUInt16LE(1,20);bytes.writeUInt16LE(2,22);
  bytes.writeUInt32LE(rate,24);bytes.writeUInt32LE(rate*6,28);bytes.writeUInt16LE(6,32);
  bytes.writeUInt16LE(24,34);bytes.write('data',36);bytes.writeUInt32LE(count*6,40);
  for(let i=0;i<count;i++){
    const v=signal(i);
    for(let ch=0;ch<2;ch++){
      const q=Math.round(v[ch]*scale);
      if(!Number.isFinite(q)||q< -scale||q>=scale)throw Error('unsafe PCM range '+name);
      bytes.writeIntLE(q,44+6*i+3*ch,3);
    }
  }
  const filename=name+'.wav';fs.writeFileSync(path.join(target,filename),bytes,{flag:'wx'});
  return {file:filename,frames:count,sha256:crypto.createHash('sha256').update(bytes).digest('hex')};
}
const equal=x=>[x,x],p=pink();
const list=[
 wav('01_sine_minus18',frames(8),n=>equal(sine(n))),
 wav('02_pink_minus20_LUFS',p.length,n=>equal(p[n])),
 wav('03_two_levels_gate',frames(8),n=>equal(sine(n,1000,n<frames(4)?-18:-60))),
 // 12 kHz with 45° phase; analog steady-state peak −6 dB, sample peak −9.0103 dBFS.
 // Linear 100 ms edge ramps avoid making an abrupt discontinuity the target.
 wav('04_between_samples',frames(8),n=>equal(sine(n,12000,-6,Math.PI/4)*Math.min(1,n/4800,(frames(8)-1-n)/4800))),
 wav('05_left_only',frames(8),n=>[sine(n),0]),
 wav('06_opposite_polarity',frames(8),n=>[sine(n),-sine(n)]),
 wav('07_short_300ms',frames(.3),n=>equal(sine(n))),
 wav('08_second_harmonic_minus40',frames(8),n=>equal(sine(n)+amp(-58)*Math.sin(2*Math.PI*2000*n/rate)))
];
fs.writeFileSync(path.join(target,'manifest.json'),JSON.stringify({rate,channels:2,bits:24,files:list},null,2)+'\n',{flag:'wx'});
console.log(list.map(x=>x.file+' '+x.frames+' '+x.sha256).join('\n'));
