// Compares the changed ring: default settings vs the original ring (must be identical), and two-stage mode results.
#include "ps2_audio_stream.h"
#include <cstdio>
#include <vector>
#include <functional>
#include <cmath>
#include <algorithm>
constexpr size_t kRate = 48000;
struct Sc { const char* n; std::function<bool(int)> f; double drift; };
int main() {
  std::vector<Sc> sc = {{"steady",[](int){return true;},0},{"2 missed",[](int s){return !(s>=600&&s<602);},0},{"5 missed",[](int s){return !(s>=600&&s<605);},0},
    {"57 fps 2 s",[](int s){return !(s>=600&&s<720&&s%20==0);},0},{"10 missed",[](int s){return !(s>=600&&s<610);},0},
    {"3% fast",[](int){return true;},0.03},{"3% slow + 5 missed",[](int s){return !(s>=600&&s<605);},-0.03}};
  for (int mode=0; mode<2; ++mode) for (auto& s : sc) {
    Spu2FrameRing ring = mode ? Spu2FrameRing(kRate/2, kRate/5, kRate*2/5, kRate/5) : Spu2FrameRing(kRate/4, kRate/25, kRate/5, kRate/10);
    if (mode) ring.setTwoStageCatchUp(true, 0.1, 0.005, 0.5, 0.05);
    std::vector<int16_t> chunk(3200, 1000), out(960); double clock=0, acc=0; int slot=0; double lo=1, hi=1; uint64_t u0=0;
    for (int t=0;t<25000;t+=10){ while(clock<=t){ if(s.f(slot)){acc+=800*(1+s.drift); size_t n=size_t(acc); acc-=n; ring.push(chunk.data(), n);} ++slot; clock+=1000.0/60;}
      if (t==8000) u0=ring.underruns();
      ring.pop(out.data(),480); double l,h; ring.takeRateExtremes(&l,&h); if(t>=8000){ lo=std::min(lo,l); hi=std::max(hi,h);} }
    std::printf("%-9s %-20s worst speed change %.2f%%, underruns %llu\n", mode?"smooth200":"classic", s.n, std::max(1-lo,hi-1)*100, (unsigned long long)(ring.underruns()-u0));
  }
}
