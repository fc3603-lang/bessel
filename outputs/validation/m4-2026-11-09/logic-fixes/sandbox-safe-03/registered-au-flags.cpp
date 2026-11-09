#include <AudioToolbox/AudioToolbox.h>
#include <iostream>
int main() {
 AudioComponentDescription wanted{kAudioUnitType_Effect,'Bssl','Hnkl',0,0};
 auto component=AudioComponentFindNext(nullptr,&wanted);
 if(!component){std::cerr<<"BESSEL component not found\n";return 1;}
 AudioComponentDescription actual{};
 if(AudioComponentGetDescription(component,&actual)) return 2;
 const bool safe=(actual.componentFlags & kAudioComponentFlag_SandboxSafe)!=0;
 std::cout<<"{\"componentFlags\":"<<actual.componentFlags<<",\"sandboxSafe\":"<<(safe?"true":"false")<<"}\n";
 return safe?0:3;
}
