//! All analysis is on the worker. No frame can be obtained from labels,
//! generated output alone, zero filling, an old run, or a repeated receipt.
use super::{AnalysisRecipe, VerifiedTake, Treatment::*};
use kirin_measure::{
    channel_layout::LayoutId,
    measure_dynamics_timing::{self as dynamics, StaticStepReadback},
    measure_group_delay as group,
    measure_harmonics as harmonics,
    measure_offline::{decay, dynamics as transition, harmonics as tone, history, level_frequency as grid, time_response as time},
    measure_probe_delay::consistent_pilot_takes,
    measure_probe_hardware::{calibration_set::HardwareCalibrationSet, HardwareContext, HardwareLevel},
    measure_probe_level::{capture_level, ProbeLevel},
    measure_probe_response::{self as response, QualifiedSweepObservation, SweepNoiseFloor},
    measure_processing_load as load,
    measure_purpose_plan::{alias, imd, stereo},
};
use std::num::NonZeroU64;

#[derive(Clone, Copy)]
pub enum MetricPlan<'a> {
    Sync,
    Pink,
    TimeStep,
    TimeBurst,
    SilentReturn,
    ToneGroup(bool),
    Column(stereo::StereoStimulusAxis),
    AttackRelease,
    Sweep,
    LogOrders,
    Impulse { hold: usize },
    GroupDelay { band: [f64; 2] },
    Step { edge: usize, plateau: usize, hold: usize },
    Static { aperture: u32 },
    Dynamics { aperture: u32, step: usize },
    Grid(grid::GridKey),
    StaticTone(grid::GridKey),
    Harmonics { bin: u32, orders: u16 },
    Imd { kind: imd::ImdDesignRecipe, peak: f64 },
    Fold { bin: u32, order: u32, peak: f64, ceiling: f64 },
    Matrix { basis: stereo::StereoStimulusBasis, peak: f64, ceiling: f64, determinant: f64 },
    Level,
    Peak,
    History { bin:usize },
    Hardware { baseline: &'a HardwareCalibrationSet<'a>, context: HardwareContext, id: NonZeroU64 },
    Decay { arrival: usize },
    Cpu,
}

pub struct TimingWindow<'a> {
    pub id: NonZeroU64,
    pub expected: &'a [load::HostBlockIdentity],
    pub observed: &'a [(load::TimingEvidence,load::TimingEvidence)],
}

#[derive(Default)]
pub struct ControlEvidence<'a> {
    pub floor: Option<SweepNoiseFloor>,
    pub harmonic_floor: Option<harmonics::HarmonicFloor>,
    pub envelope_floor_dbfs: Option<f64>,
    pub detection_floor: Option<f64>,
    pub relative_decay_floor: Option<f64>,
    pub timing: Option<TimingWindow<'a>>,
    // Receipts of separately established bypass/oversampling treatments.
    pub direct: Option<NonZeroU64>,
    pub oversampled: Option<NonZeroU64>,
}

#[path = "measure_step_repeats.rs"]
mod steps;

#[path = "measure_dynamic_repeats.rs"]
mod timing_repeats;

#[path = "measure_tone_group.rs"]
mod tone_group;
#[path = "measure_axis_repeats.rs"]
mod axis;
pub enum Reading {
    Quiet(Option<([f64;3],harmonics::HarmonicFloor)>),
    ToneGroup(Option<Vec<tone::Harmonics>>),
    Column(Option<Vec<[f64;11]>>),
    AttackRelease(Option<[[f64;4];3]>),
    TimeStep(Option<([f64;3], Option<[f64;3]>)>),
    Sync { lag_samples:f64 },
    Pink(response::pink::PinkResponse),
    Levels { trials:[[f64;4];3], true_peak:bool },
    UnqualifiedSweep,
    Sweep { observations: [QualifiedSweepObservation; 3], gain: Vec<response::RepeatedGain>, trace:Option<Vec<[Option<f64>;3]>>,lag:f64 },
    Orders(Vec<[tone::Repeatability;4]>),
    Impulse(time::ImpulseResponse),
    GroupDelay(Vec<group::GroupDelayBin>),
    Step(time::StepResponse),
    Static(StaticStepReadback),
    Dynamics(dynamics::GainStepTiming,transition::GainTransition),
    Grid(grid::GridPoint),
    StaticGap(f64, Option<[f64;2]>),
    Harmonics(harmonics::HarmonicReadback, tone::Harmonics),
    Imd(imd::ImdReadback),
    Fold(Vec<alias::AliasProductReadback>),
    Matrix(Vec<stereo::StereoTransferBin>),
    Level { sent: ProbeLevel, returned: ProbeLevel },
    History(history::HistoryVerdict),
    Hardware(HardwareLevel),
    Decay(decay::Decay),
    Cpu(load::ProcessingLoadSummary),
}

fn double(x: &[f32]) -> Vec<f64> { x.iter().copied().map(f64::from).collect() }

fn envelope(signal: &[f32], n: usize) -> Option<Vec<f64>> {
    if n == 0 || signal.len() % n != 0 { return None; }
    Some(signal.chunks_exact(n).map(|bin| {
        (bin.iter().map(|&v| f64::from(v).powi(2)).sum::<f64>() / n as f64).sqrt()
    }).collect())
}

fn stable_gain(t: &VerifiedTake, range: std::ops::Range<usize>, aperture: u32, floor: f64) -> Option<f64> {
    match dynamics::read_static_step(t.source().get(range.clone())?, t.post.get(range)?,
        aperture, t.sealed.sample_rate_hz(), floor)? {
        StaticStepReadback::Settled(gain) => Some(10f64.powf(gain.gain_db/20.)),
        StaticStepReadback::Unsettled { .. } => None,
    }
}

fn timing(t: &VerifiedTake, window: &TimingWindow<'_>) -> Option<load::ProcessingLoadSummary> {
    if t.id() != window.id || window.observed.is_empty() { return None; }
    let mut samples = Vec::with_capacity(window.observed.len());
    let mut last = None;
    for &(a,b) in window.observed {
        let k = a.block;
        if k.sample_rate_hz != t.sealed.sample_rate_hz() || k.pair_epoch != t.safety.trial().route.exact_pair
            || k.sample_position < t.first.position
            || last.is_some_and(|pos| pos != k.sample_position)
        { return None; }
        let end = k.sample_position.checked_add(i64::from(k.frames))?;
        if end > t.end { return None; }
        last = Some(end);
        samples.push(load::measure_interval(a,b)?);
    }
    load::summarize_expected(&samples, window.expected)
}

fn history_observation(t: &VerifiedTake, key: u128, bin:usize) -> Option<history::Observation> {
    Some(history::Observation {
        comparison_key: key, capture_id: t.id().get().into(),
        gain_db: metric_gain(t,MetricPlan::History{bin})?,
        phase_deg: None,
    })
}

fn average(slice: &[f32]) -> Option<f64> {
    if slice.is_empty() { return None; }
    let mean = slice.iter().map(|&v|f64::from(v)).sum::<f64>() / slice.len() as f64;
    // Require a genuinely settled plateau, not a peak or the end of a ramp.
    slice.iter().all(|&v| (f64::from(v)-mean).abs() <= 1e-6 + mean.abs() * 0.005)
        .then_some(mean)
}

fn group_matrix(a: &VerifiedTake, b: &VerifiedTake, plan: stereo::StereoSweepPlan,
    floor: f64, determinant: f64) -> Option<Reading>
{
    if a.sealed.channels() != 2 || b.sealed.channels() != 2
        || (a.pilot.lag_samples()-b.pilot.lag_samples()).abs() > 0.1 { return None; }
    use stereo::StereoStimulusAxis as Axis;
    let axes = plan.passes();
    let mut raw = Vec::new();
    for (t,axis) in [(a,axes[0]),(b,axes[1])] {
        let expected = match axis { Axis::Left=>Left, Axis::Right=>Right, Axis::Mid=>Mid, Axis::Side=>Side };
        if t.plan.treatment != expected { return None; }
        let source = plan.render_pass_offline(axis).ok()?;
        if source.len() != t.pre.len() || source.iter().zip(t.pre.iter().zip(&t.right))
            .any(|(v,(&l,&r))| v[0].to_bits()!=l.to_bits() || v[1].to_bits()!=r.to_bits()) { return None; }
        let observed = t.stereo_post.chunks_exact(2).map(|pair|[pair[0],pair[1]]).collect::<Vec<_>>();
        raw.push((source,observed,t.id()));
    }
    let passes = [0usize,1].map(|i|stereo::StereoCapturedPass {
        axis: axes[i], receipt_id: raw[i].2, pre: &raw[i].0, post: &raw[i].1,
    });
    plan.analyze_captured(passes,floor,determinant).map(Reading::Matrix)
}

fn imd_channel(t: &VerifiedTake) -> imd::ImdCapturedChannel<'_> {
    imd::ImdCapturedChannel { receipt_id: t.id(), samples: &t.post }
}
fn fold_channel(t: &VerifiedTake) -> alias::AliasCapture<'_> {
    alias::AliasCapture { receipt_id: t.id(), samples: &t.post }
}


fn measure_level_repeats(t:&VerifiedTake,rate:u32,peak:bool)->Option<[f64;4]>{
    // Return no missing-as-zero slot: all four values are observed. For
    // loudness use the integrated gate over the entire four-second body.
    let layout=if t.sealed.channels()==1{LayoutId::Mono}else{LayoutId::Stereo};
    let sent=if t.sealed.channels()==1{t.source().to_vec()}else{
        t.pre.iter().zip(&t.right).flat_map(|(&l,&r)|[l,r]).collect()
    };
    let returned=&t.stereo_post;
    let pre=capture_level(rate,layout,&sent).ok()?;
    let post=capture_level(rate,layout,returned).ok()?;
    let pair=if peak{
        [pre.capture_true_peak_dbtp?,post.capture_true_peak_dbtp?,pre.sample_peak_dbfs?,post.sample_peak_dbfs?]
    }else{
        use kirin_measure::measure_probe_level::capture_integrated_level;
        if t.source().len()!=rate as usize*4 || layout!=LayoutId::Stereo{return None}
        let integrated=capture_integrated_level(rate,layout,&sent)?;
        if (integrated+20.).abs()>=0.01 {return None}
        [integrated,capture_integrated_level(rate,layout,returned)?,
         pre.capture_true_peak_dbtp?,post.capture_true_peak_dbtp?]
    };
    pair.iter().all(|n| n.is_finite()).then_some(pair)
}

fn levels(t:&VerifiedTake,rate:u32)->Option<(ProbeLevel,ProbeLevel)>{
    let layout=if t.sealed.channels()==1{LayoutId::Mono}else{LayoutId::Stereo};
    let sent=if t.sealed.channels()==1{t.source().to_vec()}else{
        t.pre.iter().zip(&t.right).flat_map(|(&l,&r)|[l,r]).collect()
    };
    Some((capture_level(rate,layout,&sent).ok()?,capture_level(rate,layout,&t.stereo_post).ok()?))
}

// A LEVEL × FREQ grid reports the fundamental gain of each real acquisition.
// Broadband RMS would incorrectly include the contribution of distortion.
// A 1 kHz static step is not a grid reading through the initial attack.
// Use only the last 100 ms (ten 10 ms, whole-cycle windows), after checking
// a disjoint post-tail interval from this capture. An unavailable source is
// not zeroed, and no noise-floor estimate is borrowed from another take.
fn quiet_reference(t:&VerifiedTake,rate:u32)->Option<usize>{
    let tail=t.sealed.host_span()?;
    let channels=t.sealed.channels();
    let quiet=(rate/10) as usize;
    let safety=t.end.checked_add(t.pilot.lag_samples().ceil() as i64)?
        .checked_add(i64::from(rate))?.checked_add(quiet as i64)?;
    if tail.end<safety || t.plan.interval.end!=usize::try_from(t.end.checked_sub(t.first.position)?).ok()? {return None;}
    let pcm=t.sealed.samples()?;
    let start=pcm.len().checked_sub(quiet.checked_mul(channels)?)?;
    if pcm.get(start..)?.iter().any(|v| !v.is_finite() || v.abs()>=1e-5){return None}
    Some(quiet)
}

fn static_window(t:&VerifiedTake)->Option<(StaticStepReadback,usize)> {
    let rate=t.sealed.sample_rate_hz();
    if rate%100!=0 || t.source().len()!=rate as usize || t.post.len()!=rate as usize{return None}
    let quiet=quiet_reference(t,rate)?;
    // -100 dBFS is an observed upper bound here, not a made-up noise trace.
    let state=dynamics::read_static_step(t.source(),&t.post,rate/100,rate,-100.)?;
    Some((state,t.source().len().checked_sub(quiet)?))
}

fn static_readback(takes:&[VerifiedTake],key:grid::GridKey,fs:f64) ->Option<Reading>{
    if key.bin!=1000 || takes.len()!=3 {return None}
    let pre=takes[0].source();
    let input=10.*(2.*pre.iter().map(|v|f64::from(*v).powi(2)).sum::<f64>()/pre.len() as f64).log10();
    if !input.is_finite() || (input-f64::from(key.input_mdbfs)/1000.).abs()>0.1{return None}
    let (mut min,mut max)=(f64::INFINITY,f64::NEG_INFINITY);
    let mut settled=true;
    let mut start=None;
    for t in takes {
        let Some((result,offset))=static_window(t) else {return Some(Reading::StaticGap(input,None));};
        if start.is_some_and(|before|before!=offset){return None}
        start=Some(offset);
        match result{
            StaticStepReadback::Settled(g)=>{
                min=min.min(g.output_rms_dbfs); max=max.max(g.output_rms_dbfs);
            }
            StaticStepReadback::Unsettled{min_output_dbfs,max_output_dbfs}=>{
                settled=false;min=min.min(min_output_dbfs);max=max.max(max_output_dbfs);
            }
        }
    }
    if !settled {return Some(Reading::StaticGap(input,Some([min,max])))}
    let start=start?;
    let x=double(takes[0].source().get(start..)?);
    let y=takes.iter().map(|t| double(&t.post[start..])).collect::<Vec<_>>();
    let inputs=[0usize,1,2].map(|i|grid::GridTake{
        capture_id: takes[i].id().get().into(), recipe_id: takes[i].safety.trial().route.plan.into(),
        pre:&x,post:&y[i],quiet_post:None,
    });
    let point=grid::level_frequency_point(grid::GridKey{bin:100,..key},fs,inputs).ok()?;
    Some(Reading::Grid(point))
}

pub(super) fn metric_gain(t:&VerifiedTake,metric:MetricPlan<'_>)->Option<f64>{
    let rate=t.sealed.sample_rate_hz();
    if let Some((bin,skip))=match metric {
        MetricPlan::Grid(k)=>Some((k.bin,0usize)),
        MetricPlan::StaticTone(k) if k.bin==1000=>{
            let (settled,offset)=static_window(t)?;
            if !matches!(settled,StaticStepReadback::Settled(_)){return None}
            Some((100,offset))
        }
        MetricPlan::History{bin}=>Some((bin,2usize.checked_mul(rate as usize)?)),
        _=>None,
    }{
        let q=tone::analyze_coherent_tone(&double(t.source().get(skip..)?),&double(t.post.get(skip..)?),None,
            f64::from(rate),bin).ok()?;
        let gain=q.post_fundamental_dbfs-q.pre_fundamental_dbfs;
        return gain.is_finite().then_some(gain);
    }
    response::static_gain(t.source(),&t.post).ok().map(|x|x.gain_db).filter(|x|x.is_finite())
}

pub(super) fn analyse(recipe: &AnalysisRecipe<'_>, takes: &[VerifiedTake], c: &ControlEvidence<'_>) -> Option<Reading> {
    let t = takes.first()?;
    let rate = recipe.sample_rate_hz;
    let fs = f64::from(rate);
    let pre = t.source();
    let post = &t.post;
    let n = pre.len();
    let treatments = takes.iter().map(|x|x.plan.treatment).collect::<Vec<_>>();
    let same = || takes.iter().all(|x| x.source()==pre);
    let repeated = || { let [a,b,c] = takes else { return None; };
        if treatments != [Main;3] || !same() { return None; }
        consistent_pilot_takes([a.pilot,b.pilot,c.pilot]).ok()
    };
    use MetricPlan::*;
    match recipe.metric {
        Sync if n==4096 && takes.iter().all(|x|x.plan.interval==(0..4096)) =>
            repeated().map(|lag_samples|Reading::Sync{lag_samples}),
        Sync => None,
        AttackRelease=>{
            repeated()?;
            Some(Reading::AttackRelease(timing_repeats::observe(takes,rate)))
        }
        Column(axis)=>{
            let lag=repeated()?; Some(Reading::Column(c.floor.and_then(|q|axis::capture(takes,axis,rate,lag,q))))
        }
        SilentReturn => {
            repeated()?;
            Some(Reading::Quiet(tone_group::floor(takes,rate)))
        }
        ToneGroup(noise) => {
            repeated()?;
            Some(Reading::ToneGroup(tone_group::observe(takes,rate,noise,c.harmonic_floor)))
        }
        TimeBurst => {
            repeated()?;
            Some(Reading::TimeStep(steps::burst(takes,rate).map(|v|(v.percent,v.milliseconds))))
        }
        TimeStep => {
            repeated()?;
            Some(Reading::TimeStep(steps::observe(takes,rate).map(|v|(v.percent,v.milliseconds))))
        }
        Pink => {
            repeated()?;
            let input=[0,1,2].map(|i| {
                let t=&takes[i];
                response::pink::PinkInput { ticket:t.safety.ticket(),capture:t.id(),pre:t.source(),
                    post:&t.post,lag_samples:t.pilot.lag_samples() }
            });
            response::pink::pink_response(input,rate).ok().map(Reading::Pink)
        }
        Level | Peak if takes.len()==3 => {
            repeated()?;
            let [x,y,z]=takes else{return None;};
            let peak=matches!(recipe.metric,Peak);
            let read=|t|measure_level_repeats(t,rate,peak);
            Some(Reading::Levels{trials:[read(x)?,read(y)?,read(z)?],true_peak:peak})
        }
        Peak => None,
        Sweep | LogOrders => {
            let lag = repeated()?;
            // Missing or zero background is a missing measurement, never a
            // default floor or a reason to cancel unrelated AUTO recipes.
            if !c.floor.is_some_and(|x| x.is_usable()) {return Some(Reading::UnqualifiedSweep);}
            let observe = |x: &VerifiedTake| QualifiedSweepObservation::from_aligned_capture(
                recipe.safety.ticket(),x.id(),x.source(),&x.post,rate,lag,c.floor?,
            ).ok();
            if takes.iter().any(|r| r.pilot.lag_samples().floor()!=lag.floor()) { return None; }
            let mut runs = [observe(t)?,observe(&takes[1])?,observe(&takes[2])?];
            use response::log_sweep::{inverse_floor,Separated,repeated_orders};
            let separate=|| ->Option<[Separated;3]>{
                let floor=inverse_floor(pre,rate,c.floor?)?;
                let take=|i:usize|Separated::from_measured(&runs[i],rate,floor);
                Some([take(0)?,take(1)?,take(2)?])
            };
            if matches!(recipe.metric,LogOrders) {
                return Some(separate().and_then(|r| repeated_orders(&r))
                    .map_or(Reading::UnqualifiedSweep,Reading::Orders));
            }
            // The displayed impulse belongs to the identified latest take,
            // never an invented average of mismatched sample positions.
            let Some(parts)=separate() else{return Some(Reading::UnqualifiedSweep);};
            let trace=parts[2].aligned_trace();
            for (part,take) in parts.iter().zip(runs.iter_mut()) {
                if part.linear_response(take).is_none(){return Some(Reading::UnqualifiedSweep);}
            }
            let gain = response::summarize_qualified_sweep_repeats(
                recipe.safety.ticket(), [&runs[0],&runs[1],&runs[2]]
            ).ok()?;
            Some(Reading::Sweep { observations: runs,gain,trace,lag })
        }
        StaticTone(key) => {
            repeated()?;
            static_readback(takes,key,fs)
        }
        Grid(key) => {
            repeated()?;
            let source = double(pre);
            let observed = takes.iter().map(|x|double(&x.post)).collect::<Vec<_>>();
            let inputs = [0usize,1,2].map(|i| grid::GridTake {
                capture_id: takes[i].id().get().into(), recipe_id: recipe.recipe_id.get().into(),
                pre: &source, post: &observed[i], quiet_post: None,
            });
            grid::level_frequency_point(key,fs,inputs).ok().map(Reading::Grid)
        }
        Imd { kind, peak } => {
            if treatments != [Main,LowerCarrier,UpperCarrier,Direct] || c.direct!=Some(takes[3].id()) { return None; }
            let p = kind.prepare(rate,n.try_into().ok()?,peak).ok()?;
            use imd::ImdStimulus::*;
            for (x,stim) in takes.iter().zip([BothCarriers,LowerOnly,UpperOnly,BothCarriers]) {
                let planned = p.render_offline(stim);
                if x.source().len()!=n || x.source().iter().zip(planned.iter())
                    .any(|(&a,&b)| a.to_bits()!=(b as f32).to_bits()) { return None; }
            }
            p.analyze_captured(imd::ImdObservedControls {
                both: imd_channel(t), lower_only: imd_channel(&takes[1]),
                upper_only: imd_channel(&takes[2]), bypass_both: imd_channel(&takes[3]),
            }, c.detection_floor?).map(Reading::Imd)
        }
        Fold { bin, order, peak, ceiling } => {
            if treatments != [Direct,Main,Oversampled] || c.direct!=Some(t.id())
                || c.oversampled!=Some(takes[2].id()) || !same() { return None; }
            let p = alias::FoldStimulusPlan::prepare(rate,n.try_into().ok()?,bin,order,peak,ceiling).ok()?;
            if p.render_offline().ok()?.samples()!=pre { return None; }
            p.analyze_captured(alias::AliasObservedPaths {
                direct_control: fold_channel(t), without_oversampling: fold_channel(&takes[1]),
                with_oversampling: fold_channel(&takes[2]),
            },c.detection_floor?).map(Reading::Fold)
        }
        Matrix { basis, peak, ceiling, determinant } => {
            let [a,b] = takes else { return None; };
            group_matrix(a,b,stereo::StereoSweepPlan::prepare(basis,rate,peak,ceiling).ok()?,
                c.detection_floor?,determinant)
        }
        History {bin} => {
            if treatments != [QuietHistory,QuietHistory,QuietHistory,LoudHistory,LoudHistory,LoudHistory]
                || takes[0].plan.digest == takes[3].plan.digest { return None; }
            // The conditioning signal is intentionally different. Compare and
            // measure the immutable tone after it, preserving the entire proof.
            let skip=2usize.checked_mul(rate as usize)?;
            if n!=skip+rate as usize || takes.iter().any(|x|x.source().get(skip..)!=pre.get(skip..))
                || takes[..3].iter().any(|x| x.source()[..skip].iter().any(|&v|v!=0.))
                || takes[3..].iter().any(|x| x.source()[..skip].iter().all(|&v|v==0.)){return None;}
            let observe = |i: usize| history_observation(&takes[i],recipe.recipe_id.get().into(),bin);
            for group in takes.chunks_exact(3) {
                consistent_pilot_takes([group[0].pilot,group[1].pilot,group[2].pilot]).ok()?;
                if group.iter().any(|x|x.plan.digest!=group[0].plan.digest) { return None; }
            }
            let verdict=history::classify_history(
                [observe(0)?,observe(1)?,observe(2)?], [observe(3)?,observe(4)?,observe(5)?]);
            (!matches!(verdict,history::HistoryVerdict::Unknown)).then_some(Reading::History(verdict))
        }
        Harmonics { bin, orders } => {
            if treatments != [Main,Floor] || takes[1].source().iter().any(|&x|x!=0.) { return None; }
            let a = tone::analyze_coherent_tone(&double(pre),&double(post),Some(&double(&takes[1].post)),fs,bin as usize).ok()?;
            Some(Reading::Harmonics(harmonics::coherent_harmonics(post,rate,bin,orders,c.harmonic_floor?)?,a))
        }
        _ if treatments != [Main] => None,
        Impulse { hold } => {
            let at = pre.iter().position(|x|*x!=0.)?;
            if at < hold || n.checked_sub(at)? <= hold || pre[at+1..].iter().any(|&x| x!=0.) { return None; }
            time::impulse_response(&double(post),fs,hold).ok().map(Reading::Impulse)
        }
        GroupDelay { band } => {
            if pre.iter().filter(|&&x|x!=0.).count()!=1 { return None; }
            group::impulse_group_delay(post,rate,band,c.detection_floor?).map(Reading::GroupDelay)
        }
        Step { edge, plateau, hold } => {
            if edge < plateau || n.checked_sub(edge)? < plateau || plateau==0 { return None; }
            let baseline = average(&post[edge-plateau..edge])?;
            let target = average(&post[n-plateau..])?;
            time::step_or_burst_response(&double(&post[edge..]),fs,baseline,target,hold).ok().map(Reading::Step)
        }
        Static { aperture } => dynamics::read_static_step(pre,post,aperture,rate,c.envelope_floor_dbfs?).map(Reading::Static),
        Dynamics { aperture, step } => {
            let floor = c.envelope_floor_dbfs?;
            if step >= n { return None; }
            let start = stable_gain(t,0..step,aperture,floor)?;
            let end = stable_gain(t,step..n,aperture,floor)?;
            let a = envelope(&pre[step..],aperture as usize)?;
            let b = envelope(&post[step..],aperture as usize)?;
            let ratios = a.iter().zip(&b).map(|(&x,&y)| (y/x) as f32).collect::<Vec<_>>();
            let estimate = dynamics::measure_gain_step_timing(&ratios,start as f32,end as f32,aperture,rate)?;
            let fit = transition::gain_transition(&a,&b,f64::from(aperture)/fs,start,end).ok()?;
            Some(Reading::Dynamics(estimate,fit))
        }
        Level=>{let (sent,returned)=levels(t,rate)?;Some(Reading::Level{sent,returned})}
        Hardware { baseline, context, id } => {
            if context.sample_rate_hz != rate || baseline.calibration_id()!=id.get() { return None; }
            let gain = response::static_gain(pre,post).ok()?;
            baseline.level(context,gain.input_rms_dbfs,gain.output_rms_dbfs).ok().map(Reading::Hardware)
        }
        Decay { arrival } => {
            if pre.iter().filter(|&&x|x!=0.).count()!=1 { return None; }
            decay::energy_decay(&double(post),arrival,fs,c.relative_decay_floor).ok().map(Reading::Decay)
        }
        Cpu => timing(t,c.timing.as_ref()?).map(Reading::Cpu),
    }
}
