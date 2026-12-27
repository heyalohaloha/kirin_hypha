#include "signal/MeasuredStoppedCadenceProducerV2.h"
#include <cassert>
using hypha::signal_product::MeasuredStoppedCadenceProducerV2;
int main()
{
    MeasuredStoppedCadenceProducerV2 worker;
    MeasuredStoppedCadenceProducerV2::Window data {};
    assert (! worker.mightHaveFreshWindow(100));
    for (unsigned i=0; i<8; ++i) {
        worker.record({128*i,1000+i,2000+i,128},true,i!=0);
        if (i<7) assert(!worker.mightHaveFreshWindow(2100));
    }
    assert (! worker.mightHaveFreshWindow(2006)); // latest timestamp still in future
    assert (worker.mightHaveFreshWindow(2007));
    assert (worker.copyUnderPassiveRevision(2007,data));
    assert (worker.mightHaveFreshWindow(100002006));
    assert (!worker.mightHaveFreshWindow(100002007)); // same boundary as full reader
    assert (!worker.copyUnderPassiveRevision(100002007,data));
    worker.record({1024,1008,2008,128},false,false);
    assert (!worker.mightHaveFreshWindow(2010));
}
