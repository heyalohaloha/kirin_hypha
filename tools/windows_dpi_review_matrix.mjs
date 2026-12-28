// Static projection and evidence checklist, not a renderer or Windows host test.
const displays=[1,1.25,1.5,2];
const presets=[[300,200,100],[375,250,125],[450,300,150],[600,400,200],[900,600,300]];
const hosts=['Cubase','Studio Pro','REAPER','Sonar','Pro Tools'];
export function projection(width,height,scale,unitFont,strokeLogical=1){
 if(![width,height,scale,unitFont,strokeLogical].every(Number.isFinite)||width<=0||height<=0||scale<=0||unitFont<=0||strokeLogical<=0)throw Error('valid positive geometry required');
 // Logical dimensions are never multiplied by plug-in size a second time.
 // Actual host scaling, glyph rasterization and hit-testing need observations.
 return {widthPx:Math.ceil(width*scale),heightPx:Math.ceil(height*scale),fontHeightNominalPx:unitFont*scale,strokeNominalPx:strokeLogical*scale,actualHostScale:null,render:'not_observed',hit:'not_observed'};
}
export function matrix(){
 return hosts.flatMap(host=>displays.flatMap(scale=>presets.map(([width,height,preset],i)=>({host,osScale:scale*100,preset,width,height,...projection(width,height,scale,[11,11,11,12,14][i])}))));
}
export function classifyObservation(expected, observed){
 if(!observed)return {state:'not_observed'};
 // A measured host-scale override is not an OS-scale reading. Keep them separate.
 const {effectiveScale,widthPx,heightPx,glyphReadable,strokeVisible,clickMatches}=observed;
 if(!Number.isFinite(effectiveScale)||effectiveScale<=0||!Number.isSafeInteger(widthPx)||!Number.isSafeInteger(heightPx)||[glyphReadable,strokeVisible,clickMatches].some(x=>typeof x!=='boolean'))
  return {state:'incomplete'};
 const target=projection(expected.width,expected.height,effectiveScale,11);
 const sizeWithinOnePx=Math.abs(widthPx-target.widthPx)<=1&&Math.abs(heightPx-target.heightPx)<=1;
 return {state:'observed_only',sizeWithinOnePx,glyphReadable,strokeVisible,clickMatches,effectiveScale,osScale:expected.osScale,projectionOnly:true,releaseGrade:'not_assessed'};
}
if(process.argv[1]&&process.argv[1].endsWith('/windows_dpi_review_matrix.mjs')){
 const cols=['host','osScale','preset','width','height','widthPx','heightPx','fontHeightNominalPx','strokeNominalPx','actualHostScale','render','hit'];
 console.log(cols.join('\t'));
 for(const r of matrix())console.log(cols.map(k=>r[k]??'unknown').join('\t'));
}
