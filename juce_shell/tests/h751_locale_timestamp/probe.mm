#include <juce_core/juce_core.h>
#include <locale>
#include <clocale>
#include <ctime>
#include <cstdio>
#ifndef OLD
#include "HyphaEvidenceTimestamp.h"
#endif
struct Trial { const char* zone; const char* utc; const char* local; };
int main() {
 const Trial trials[]={
  {"Europe/Berlin","2026-10-25T00:30:00.125Z","2026-10-25T02:30:00.125+02:00"},
  {"Europe/Berlin","2026-10-25T01:30:00.125Z","2026-10-25T02:30:00.125+01:00"},
  {"America/New_York","2026-11-01T05:30:00.125Z","2026-11-01T01:30:00.125-04:00"},
  {"America/New_York","2026-11-01T06:30:00.125Z","2026-11-01T01:30:00.125-05:00"},
  {"Asia/Tokyo","2026-12-31T18:30:00.125Z","2027-01-01T03:30:00.125+09:00"},
  {"Asia/Kathmandu","2026-12-31T18:30:00.125Z","2027-01-01T00:15:00.125+05:45"},
  {"UTC","2026-12-31T18:30:00.125Z","2026-12-31T18:30:00.125Z"}
 };
 bool ok=true;
 for(auto loc:{"C","de_DE.UTF-8","tr_TR.UTF-8","fr_FR.UTF-8","de_DE.UTF-8"}){
  if(!std::setlocale(LC_ALL,loc))return 2;
  unsigned passed=0;
  for(const auto& v:trials){
   if(setenv("TZ",v.zone,1)) return 2;
   tzset();
   const auto src=juce::Time::fromISO8601(v.utc);
#ifdef OLD
   const auto rendered=src.toISO8601(true);
#else
   const auto rendered=hypha::evidence_timestamp::localIso8601(src);
#endif
   const auto delta=juce::Time::fromISO8601(rendered).toMilliseconds()-src.toMilliseconds();
   const bool pass=rendered==v.local&&delta==0;
   if(pass) ++passed;
   else std::printf("%s %s output=%s expected=%s delta=%lld\n",loc,v.zone,rendered.toRawUTF8(),v.local,(long long)delta);
  }
  std::printf("%s %u/7\n",loc,passed);
  ok=ok&&passed==7;
 }
 return ok?0:1;
}
