#include "../../src/HyphaRestoreDisconnectFlag.h"
#include <string_view>
#include <cassert>
#include <iostream>
using hypha::state_restore::savedDisconnectFlag;
int main(int argc,char** argv)
{
    for (const auto token : {"1","true","TRUE","TrUe"})
        assert(savedDisconnectFlag(token) == true);
    for (const auto token : {"0","false","FALSE","FaLsE"})
        assert(savedDisconnectFlag(token) == false);
    for (const auto token : {""," ","unknown","truth","1not-a-flag","yes","no"," 1","2","-1",u8"?”","false extra"})
        for (const bool alreadyDisconnected : {false,true})
            assert(savedDisconnectFlag(token).value_or(alreadyDisconnected) == alreadyDisconnected);
    // Plain XML fixture attributes are also driven into this exact decoder
    // from the outside harness. Do not emulate pair authorization or auto start.
    if (argc == 3) {
        const bool latch = std::string_view{argv[2]}=="1";
        std::cout << (savedDisconnectFlag(argv[1]).value_or(latch) ? "1" : "0");
    }
}
