#include "KikiAudioContinuity.h"
#include <array>
#include <cassert>
#include <cstdio>
int main() {
 Kiki::AudioContinuity continuity;std::array<int16_t,256> samples;
 samples.fill(16000);continuity.Fill(samples.data(),64,64,2);
 assert(samples[0]==500 && samples[62]==16000 && samples[126]==16000);
 samples.fill(16000);continuity.Fill(samples.data(),8,64,2);
 assert(samples[14]==16000 && samples[16]==15500 && samples[78]==0 && samples[126]==0);
 samples.fill(-16000);continuity.Fill(samples.data(),64,64,2);
 assert(samples[0]==-500 && samples[62]==-16000 && samples[126]==-16000);
 // A starvation fade spans small pump chunks instead of restarting each time.
 samples.fill(16000);continuity.Fill(samples.data(),64,64,2);
 continuity.Fill(samples.data(),0,4,2);assert(samples[0]==15500 && samples[6]==14000);
 continuity.Fill(samples.data(),0,4,2);assert(samples[0]==13500 && samples[6]==12000);
 continuity.Reset();continuity.Fill(samples.data(),0,64,2);for(unsigned i=0;i<128;++i)assert(samples[i]==0);
 std::puts("Audio gaps fade without replay, added latency, or cross-chunk resets");
}
