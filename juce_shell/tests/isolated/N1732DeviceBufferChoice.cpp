#include "../../src/HyphaRestoreDeviceBufferChoice.h"
#include <cassert>
#include <iostream>
using hypha::state_restore::savedBufferChoice;
int main(){
 for(auto s: {"","4097","9999","99999","128foo","-1"," 128","+128","128.0","00000",u8"１２８"}) assert(savedBufferChoice(s)==0);
 for(auto s: {"64","128","256","512","1024","2048","4096"}) assert(savedBufferChoice(s)>0);
 assert(savedBufferChoice("4096")==4096);
 std::cout<<"19/19 strict preselection tests\n";
}
