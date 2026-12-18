"""Exercise the runtime cache with host memory standing in for Vulkan blocks."""
from pathlib import Path
import subprocess
import tempfile

src = Path("runtime/src/nvn/nvn_buffer_cache.cpp").read_text()
code = r"""
#include <bits/stdc++.h>
using VkBuffer=int;
using VkDeviceMemory=int;
constexpr int VK_NULL_HANDLE=0;
enum {kUploadOther,kUploadVertex,kUploadIndex,kReadCache};
int g_upload_kind=kUploadVertex;
namespace plat {uint64_t monotonic_ns(){return 1;}}
uint64_t hashes=0, done=0, serial=1;
uint64_t hash_memory(const uint8_t* p,uint64_t n){
    ++hashes;
    return std::hash<std::string_view>{}({(const char*)p,n & ~7ull});
}
bool async_gpu(){return true;}
uint64_t frame_completed(){return done;}
uint64_t frame_recording_serial(){return serial;}
void frame_guest_read(const uint8_t*,uint64_t,int){}
void log(const char*, ...){}
struct Upload {VkBuffer buffer; uint64_t offset; uint8_t* ptr;};
"""
code += src[src.index("constexpr uint64_t kBlock"):src.index("bool add_block()")]
code += """
bool add_block(){
    if ((g_blocks.size()+1)*kBlock>budget()) return false;
    g_blocks.push_back({1,0,new uint8_t[kBlock],0});
    return true;
}
"""
code += src[src.index("uint32_t size_class("):src.index("}  // namespace nx::nvn::replay")].replace("}  // namespace", "")
code += r"""
int main(){
    setenv("NX_BUFFER_CACHE","2",1);
    setenv("NX_MALI_ADAPTIVE","1",1);
    setenv("NX_BUFFER_CACHE_MB","32",1);
    assert(budget()==2*kBlock);
    std::vector<uint8_t> a(4099,3), b(4099,4);
    Upload u{};
    auto take=[&](auto& data){return cache_upload(data.data(),data.size(),data.size(),16,u,0);};
    cache_begin_submit();
    assert(!take(a));
    cache_begin_submit();
    assert(take(a));
    auto old=u.ptr;
    assert(take(a) && old==u.ptr);
    a.back()++;
    assert(!take(a));
    cache_begin_submit();
    assert(g_retired.size()==1 && old[4098]==3);
    assert(take(a) && u.ptr!=old && u.ptr[4098]==4);
    done=1;
    ++serial;
    cache_begin_submit();
    assert(g_retired.empty());
    Slot lower, upper;
    assert(alloc(4,upper,kBlock-4096) && upper.offset==kBlock-4096);
    assert(alloc(4,lower,0) && lower.offset==upper.offset-4096);
    assert(alloc(4,upper,kBlock-4096) && upper.block==1);
    g_blocks[1].used=kBlock;
    assert(alloc(4,lower,0) && lower.block==0);
    g_blocks[0].used=kBlock;
    assert(!take(b));
    cache_begin_submit();
    assert(!take(b) && g_stats_cache.full==1);
    auto before=hashes;
    assert(!take(b) && hashes==before);
    assert(take(a) && hashes==before+1);
    for(int i=0;i<43;++i) cache_begin_submit();
    assert(!take(b));
    cache_begin_submit();
    assert(!take(b) && g_pressure);
    do { cache_begin_submit(); } while(g_submits%16);
    assert(g_entries.empty() && !g_retired.empty());
    done=serial;
    cache_begin_submit();
    assert(g_retired.empty() && g_used==0);
    // A changing byte in the middle never qualifies as a reusable upload.
    std::vector<uint8_t> moving(4099,7);
    auto initial = hashes;
    for(int i=0;i<9;++i){
        cache_begin_submit();
        moving[2011]++;
        assert(!take(moving));
    }
    assert(hashes==initial+3 && g_stats_cache.dynamic_skips==6);
    cache_begin_submit();
    assert(!take(moving));
    cache_begin_submit();
    assert(take(moving) && !memcmp(u.ptr,moving.data(),moving.size()));
    moving[123]++;
    assert(!take(moving));
    for(auto& block:g_blocks) delete[] block.ptr;
}
"""
with tempfile.TemporaryDirectory() as tmp:
    exe = str(Path(tmp) / "cache")
    subprocess.run(["g++","-std=c++20","-O2","-x","c++","-","-o",exe],input=code,text=True,check=True)
    subprocess.run([exe],check=True)
