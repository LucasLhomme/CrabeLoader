#include "health_cheats.hpp"
#include <cstdio>
bool testHealthDetours();
int main(){
 std::uintptr_t values[64]{};
 if(chooseHealthTarget(values,64))return 1;
 for(unsigned i=0;i<8;++i)values[i]=100;
 if(chooseHealthTarget(values,64)!=100)return 2;
 for(unsigned i=8;i<16;++i)values[i]=200;
 if(chooseHealthTarget(values,64))return 3;
 for(unsigned i=16;i<24;++i)values[i]=100;
 if(chooseHealthTarget(values,64)!=100)return 4;
 if(!testHealthDetours())return 5;
 puts("Health cheats PASS: HUD votes, native detours, God Mode, refill, one-shot damage, hero exclusion, healing/zero preservation, disable and unknown-target guard");return 0;
}
