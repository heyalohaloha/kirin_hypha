from pathlib import Path
import sys
p=Path(sys.argv[1]) / 'crates/kirin_hypha_ffi/src'
src=(p/'measure_product_status.rs').read_text()
fn=src[src.index('// Additive read-only sideband.'):]
auto=(p/'measure_product_auto_journey.rs').read_text()
journey=auto[auto.index('    // Describes only'):auto.rindex('}')]
body=(p/'measure_product_body.rs').read_text()
mark=body[body.index('    // Read only: use the same mark'):body.index('    pub(super) fn press',body.index('    // Read only: use the same mark'))]
h='''#![allow(dead_code)]
use std::time::{Duration, Instant};
use std::num::NonZeroU64 as Id;
mod kirin_measure { pub(crate) mod measure_auto_inventory { pub(crate) mod session {
#[derive(Clone,Copy)] pub enum Family { Safety, Sync, Sweep, Pink, AttackRelease, Step, Burst,
Harmonics18, Harmonics6, NoiseFloor, Thdn, Smpte, TwinTone, HarmonicSweep, Alias, Left, Right,
Mid, Side, Loudness, TruePeak, TruePeakPair, Hardware, Cpu, LowHarmonics, LowModulation, LowStep }
#[derive(Clone,Copy)] pub enum Cell { Single(Family), Gain(u16,i16), Static(i16), HistoryGain(u16,i16), HistoryStatic(i16) }
}}}
use kirin_measure::measure_auto_inventory::session::{Cell, Family};
#[derive(Clone,Copy,PartialEq)] struct Pair { generation:u64, plan:u64, run:u64, take:u64,clock:u64 }
#[derive(Clone,Copy,PartialEq)] struct Prepared { pair:Pair, preparation:u64 }
#[derive(Clone,Copy,PartialEq)] struct ProbeRunBinding(u64);
impl ProbeRunBinding { fn ticket(self)->u64{self.0} }
#[derive(Clone,Copy)] struct Mark(ProbeRunBinding,Id);
impl Mark {fn for_run(self,safety:ProbeRunBinding)->Option<ProbeRunBinding>{(self.0==safety).then_some(self.0)}fn capture_id(self)->Id{self.1}}
struct Series {issued:Option<Mark>,last:Prepared,safety:ProbeRunBinding,deadline:Instant}
struct PointId {run:Id,ordinal:u32}
struct Recipe{plan:Id,cell:Cell,actual_hz:f64,level_cdbfs:i16}
struct RecipeTicket{point:PointId,recipe:Recipe}
struct Journey{pending:Option<RecipeTicket>,owner:u64,parked:bool,first:Prepared,cursor:u32}
enum Schedule{Body(Series),Safety}
struct Origin{changed:bool}
struct Phase {armed:bool,press:Option<Id>,origin:Origin,schedule:Schedule,journey:Option<Journey>}
struct ProductCapture{automatic:u8,phase:Phase,delivered:bool,binding:ProbeRunBinding,spec:Prepared}
struct PostControl{short:bool,tail:bool}
impl PostControl{fn pre_stopped_short(&self)->bool{self.short}fn only_the_tail_is_left(&self)->bool{self.tail}}
struct TrialControl{stopped:bool,post_control:PostControl}
struct KirinSignalTrialOwner{product:Option<ProductCapture>,control:TrialControl}
'''
f='''fn id(i:u64)->Id {Id::new(i).unwrap()}
fn fixture(ordinal:u32, cell:Cell)->KirinSignalTrialOwner{
 let prepared=Prepared{pair:Pair{generation:11,plan:22,run:33,take:44,clock:66},preparation:55};
 let binding=ProbeRunBinding(7);
 let phase=Phase{armed:true,press:Some(id(777)),origin:Origin{changed:false},
  schedule:Schedule::Body(Series{issued:Some(Mark(binding,id(44))),last:prepared,safety:binding,deadline:Instant::now()+Duration::from_secs(60)}),
  journey:Some(Journey{pending:Some(RecipeTicket{point:PointId{run:id(10),ordinal},
    recipe:Recipe{plan:id(22),cell,actual_hz:1000.,level_cdbfs:-1800}}),owner:7,parked:false,
    first:Prepared{pair:Pair{run:10,..prepared.pair},..prepared},cursor:ordinal})};
 KirinSignalTrialOwner{product:Some(ProductCapture{automatic:1,phase,delivered:false,binding,spec:prepared}),
 control:TrialControl{stopped:false,post_control:PostControl{short:false,tail:false}}}
}
fn read(owner:&KirinSignalTrialOwner) -> (bool,[u8;80]) {
 #[repr(align(8))]struct WordAligned([u8;80]);
 let mut buffer=WordAligned([0xE5;80]);
 let ok=unsafe{kirin_hypha_product_current_item(owner,buffer.0.as_mut_ptr().cast())};
 (ok,buffer.0)
}
fn main(){
 let mut off=fixture(1,Cell::Gain(1,-1800));off.product.as_mut().unwrap().phase.armed=false;
 assert_eq!(read(&off),(false,[0xE5;80])); // no real start
 let first=fixture(1,Cell::Gain(1,-1800));let a=read(&first);assert!(a.0);assert_eq!(a.1[78],27);assert_eq!(a.1[79],1);
 let changed=fixture(2,Cell::Single(Family::Pink));let b=read(&changed);assert!(b.0);assert_ne!(a.1,b.1);assert_eq!(b.1[78],3);
 let mut stop=fixture(2,Cell::Static(-1800));stop.control.stopped=true;assert_eq!(read(&stop),(false,[0xE5;80]));
 let mut handed=fixture(3,Cell::Static(-1800));if let Schedule::Body(ref mut body)=handed.product.as_mut().unwrap().phase.schedule{body.issued=None;}
 assert_eq!(read(&handed),(false,[0xE5;80]));
 let mut foreign=fixture(3,Cell::Static(-1800));foreign.product.as_mut().unwrap().spec.pair.generation=99;
 assert_eq!(read(&foreign),(false,[0xE5;80]));
 let mut tail=fixture(3,Cell::Static(-1800));tail.control.post_control.tail=true;assert_eq!(read(&tail),(false,[0xE5;80]));
 println!("exact read-only FFI/recipe/mark decision bodies over isolated native tickets: active, changed, STOP, released, foreign, tail; false leaves all 80 bytes unchanged");
}
'''
Path(sys.argv[2]).write_text(h+'impl Journey {\n'+journey.replace('pub(super)','pub(crate)')+'}\nimpl Series {\n'+mark.replace('pub(super)','pub(crate)')+'}\n'+fn+f)
