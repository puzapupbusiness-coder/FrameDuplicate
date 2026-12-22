#include <initializer_list>
#include "pipeline/PerformanceGuard.h"
#include <cassert>
int main() {
    PerformanceGuard g;
    assert(g.Scale(2160,false,false)==2 && g.Scale(2160,false,true)==4);
    assert(g.Scale(1080,false,false)==1 && g.Scale(1080,false,true)==2);
    g.Update(60,0,50,0,0,false);
    g.Update(40,80,95,12,1,true);
    assert(!g.economy);
    g.Update(40,80,95,12,1,true);
    assert(g.economy);
    for(int pause : {4,8,16,32,32}) {
        for(int i=0;i<2;++i) assert(!g.Update(30,45,95,15,1,true));
        assert(g.Update(30,45,95,15,1,true)==pause);
        g.Update(60,0,85,0,0,false);
    }
    for(int i=0;i<9;++i) assert(!g.Update(60,120,60,6,.4,true));
    assert(g.economy);
    g.Update(60,120,60,6,.4,true);
    assert(!g.economy);
    PerformanceGuard natural;
    natural.Update(60,0,30,0,0,false);
    for(int i=0;i<60;++i) assert(!natural.Update(30,60,10,3,.93,true));
    assert(natural.economy);
    PerformanceGuard low;
    low.Update(30,0,-1,0,0,false);
    assert(low.economy);
    for(int i=0;i<60;++i) assert(!low.Update(30,60,-1,0,.6,true));
    for(int i=0;i<2;++i) assert(!low.Update(30,30,-1,0,1,true));
    assert(low.Update(30,30,-1,0,1,true)==4);
}

