#include "mali11_visibility.h"
#include <cassert>
using namespace nx::nvn::vis11;
int main() {
    Group g;
    assert(g.result() == -1 && !eligible(0,0,true));
    assert(g.begin(44,3) && g.result() == -1);
    assert(!g.begin(44,4) && g.draws == 2);
    assert(g.end() == 3 && g.end() == -1 && g.result() == 3);
    assert(!g.begin(44,4) && g.result() == -1); // pass cut
    g = {};
    assert(!g.begin(44,-1) && g.result() == -1); // exhausted pool
    g = {};
    assert(!g.begin(0,1) && g.result() == -1);
    g = {};
    assert(g.begin(44,0) && !g.begin(45,1));
    assert(g.end() == 0 && g.result() == -1);
    assert(eligible(44,44,true) && !eligible(44,45,true) && !eligible(44,44,false));
}
