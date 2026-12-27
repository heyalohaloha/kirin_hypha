#include <juce_core/juce_core.h>
#ifndef OLD
#include "HyphaJsonText.h"
#endif
#include <clocale>
#include <cstdio>
#include <locale>
#include <limits>
#include <random>
#include <vector>

static juce::var objectWith(double value, int i) {
 auto v=std::make_unique<juce::DynamicObject>();
 v->setProperty ("d", value);
 v->setProperty ("i",juce::int64(9007199254740993LL+i));
 v->setProperty ("name",juce::String::fromUTF8(u8"日本 🎚 Iİıi \" \\ \t"));
 juce::Array<juce::var> nested{ true, juce::var(), value, i };
 v->setProperty ("nested",juce::var(std::move(nested)));
 return juce::var(v.release());
}

static bool sameNumber(const juce::var& a, const juce::var& b)
{
 if(a.isDouble() && b.isDouble()){
   const auto x=static_cast<double>(a),y=static_cast<double>(b);
   return x==y || (std::isnan(x)&&std::isnan(y));
 }
 return a.equalsWithSameType(b);
}
static juce::String output(const juce::var& value,bool oneline,int maxdigits) {
#ifdef OLD
 return juce::JSON::toString(value,oneline,maxdigits);
#else
 return hypha::json_text::toString(value,oneline,maxdigits);
#endif
}

int main() {
 std::vector<double> vals={0.,-0.,0.0001,0.6,1e-7,1e15,-0.6,-1.0, 0.425,12.5,
   std::numeric_limits<double>::quiet_NaN(),std::numeric_limits<double>::infinity(),
   -std::numeric_limits<double>::infinity(),std::numeric_limits<double>::max(),
   std::numeric_limits<double>::denorm_min()};
 for(double b:{1e-5,1e-4,1e-3,1e-2,1e-1,1.,10.,1e2,1e3,1e4,1e5,1e6}) {
  const double below=std::nextafter(b,0.), above=std::nextafter(b,2*b);
  vals.insert(vals.end(),{below,b,above,-below,-b,-above});
 }
 std::mt19937_64 sample(751);
 while(vals.size()<5000) {
  double v; auto bits=sample(); static_assert(sizeof(v)==sizeof(bits));
  std::memcpy(&v,&bits,sizeof(v)); vals.push_back(v);
 }
 using Text=std::array<juce::String,2>;
 std::vector<Text> baseline;
 std::vector<std::array<juce::var,2>> parsedBaseline;
 std::setlocale(LC_ALL,"C"); std::locale::global(std::locale::classic());
 for(unsigned index=0;index<vals.size();++index) {
   const auto object=objectWith(vals[index],int(index));
   baseline.push_back({juce::JSON::toString(object,false,15),juce::JSON::toString(object,true,17)});
   std::array<juce::var,2> read;
   for(bool compact:{false,true})
     if(!juce::JSON::parse(baseline.back()[compact],read[compact]).wasOk())return 3;
   parsedBaseline.push_back(read);
 }
 bool all=true;
 for(auto loc:{"C","de_DE.UTF-8","tr_TR.UTF-8","fr_FR.UTF-8","de_DE.UTF-8"}) {
   if(!std::setlocale(LC_ALL,loc))return 2;
   std::locale::global(loc[0]=='C'?std::locale::classic():std::locale(loc));
   unsigned same=0,read=0,oldRead=0,streams=0;
   for(unsigned i=0;i<vals.size();++i) {
    const auto obj=objectWith(vals[i],int(i));
    bool samePair=true,readPair=true,oldPair=true;
    for(bool compact:{false,true}) {
      const auto before=baseline[i][compact];
      const auto next=output(obj,compact,compact?17:15);
      if (before!=next) {
        if(samePair&&i<4) std::printf("%s i=%u byte mismatch C=%s actual=%s\n",loc,i,before.toRawUTF8(),next.toRawUTF8());
        samePair=false;
      }
      juce::var parsed, reference;
      bool old=juce::JSON::parse(before,reference).wasOk();
      oldPair=oldPair&&old&&reference.getDynamicObject()!=nullptr
        &&sameNumber(reference.getProperty("d",{}),parsedBaseline[i][compact].getProperty("d",{}));
      readPair=readPair&&juce::JSON::parse(next,parsed).wasOk()&&parsed.getDynamicObject()!=nullptr
        &&sameNumber(parsed.getProperty("d",{}),parsedBaseline[i][compact].getProperty("d",{}))
        &&parsed.getProperty("i",{}).equalsWithSameType(reference.getProperty("i",{}))
        &&parsed.getProperty("name",{}).equalsWithSameType(reference.getProperty("name",{}));
    }
    same+=samePair; read+=readPair; oldRead+=oldPair;
    juce::MemoryOutputStream direct;
#ifdef OLD
    juce::JSON::writeToStream(direct,obj,true,17);
#else
    hypha::json_text::writeToStream(direct,obj,true,17);
#endif
    streams+=(direct.toUTF8()==baseline[i][true]);
   }
   std::printf("%s paired bytes=%u/5000 readback=%u/5000 old-parse=%u/5000 stream=%u/5000\n",loc,same,read,oldRead,streams);
   all=all&&same==5000&&read==5000&&oldRead==5000&&streams==5000;
 }
 return all?0:1;
}
