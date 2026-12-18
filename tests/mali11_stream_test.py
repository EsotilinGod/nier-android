"""Run the real replay upload logic with a CPU stand-in for the Vulkan ring."""
from pathlib import Path
import tempfile
import subprocess

src=Path("runtime/src/nvn/nvn_dedup.cpp").read_text()
src=src[:src.index("// c[0],")].replace('#include "nvn_draw_state.h"',r'''
#include <cassert>
struct Upload {int buffer;uint64_t offset;uint8_t* ptr;};
enum UploadKind {kUploadOther,kUploadVertex,kUploadIndex,kUploadBlock,kUploadKinds};
namespace nx::nvn::replay {extern UploadKind g_upload_kind;}
int kReadDedup;
void frame_guest_read(const uint8_t*,uint64_t,int){}
bool cache_upload(const uint8_t*,uint64_t,uint64_t,uint64_t,Upload&,uint64_t){return false;}
bool async_gpu(){return true;}
uint8_t storage[64000000];
uint64_t pos=0;
Upload upload_alloc(uint64_t size,uint64_t align,uint64_t prefix) {
    pos=(std::max(pos,prefix)+align-1)&~(align-1);
    auto p=pos;pos+=size;assert(pos<=sizeof storage);return {1,p,&storage[p]};
}
''')+r'''
}
namespace nx::nvn {uint64_t hash_memory(const uint8_t*,uint64_t){return 0;}}
int main(){
    using namespace nx::nvn::replay;
    namespace stream = nx::nvn::stream11;
    setenv("NX_MALI_GEOMETRY","1",1);
    setenv("NX_MALI_COPY_KB","256",1);
    std::vector<uint8_t> a(4100000,42);
    g_upload_kind=kUploadVertex;
    auto read=[&](int n){return dedup_upload(a.data(),n,(n+15)&~15,16,0);};
    for(int n=1200000;n<=3300000;n+=100000){
        a[n-1]=uint8_t(n/100000);
        auto u=read(n);
        assert(!memcmp(a.data(),u.ptr,n));
    }
    printf("copied %llu, avoided %llu, reserved %llu\n",(unsigned long long)g_copied,
        (unsigned long long)stream::stats.saved,(unsigned long long)stream::reserved);
    if(stream::enabled()) assert(stream::stats.appends>10 && g_copied<10000000);
    else assert(stream::stats.appends==0 && g_copied==49500000);
    auto prior=read(3300000);
    dedup_invalidate(a.data()+4096,1);
    a[4096]=99;
    auto after=read(3400000);
    assert(prior.ptr!=after.ptr && after.ptr[4096]==99 && prior.ptr[4096]==42);
    dedup_reset();
    assert(!stream::reserved);
    auto pad=read(65537);
    auto grow=read(70000);
    assert(pad.ptr!=grow.ptr && pad.ptr[65537]==0);
    assert(stream::stats.parallel>0);
    g_upload_kind=kUploadBlock;
    assert(!memcmp(a.data(),read(350000).ptr,350000));
    assert(stream::stats.blocks==1);
    stream::reserved=8ull<<20;
    assert(stream::capacity(100000)==100000);
}
'''
with tempfile.TemporaryDirectory() as tmp:
    import os
    exe=str(Path(tmp)/"stream")
    subprocess.run(["g++","-std=c++20","-O2","-pthread","-Iruntime/src/nvn","-x","c++","-","-o",exe],input=src,text=True,check=True)
    for mode in ("0","1"):
        subprocess.run([exe],env=dict(os.environ,NX_MALI_STREAM=mode),check=True)
