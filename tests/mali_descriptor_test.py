"""Exercise the actual descriptor resolver and framebuffer comparator with host handles."""
from pathlib import Path
from subprocess import check_output, run
from tempfile import TemporaryDirectory
import os

src = Path('runtime/src/nvn')
sets = (src / 'nvn_sets.cpp').read_text()
passes = (src / 'nvn_renderpass.cpp').read_text()
fb = passes[passes.index('struct FramebufferKey'):passes.index('std::map<FramebufferKey')]
start = sets.index('template <typename H>\nuint64_t handle_bits')
resolver = sets[sets.index('struct SetWrite'):sets.index('bool set_cache_on()')]
resolver += sets[start:sets.index('}  // namespace', start)]
test = r"""#include <cassert>
#include <cstdint>
#include <cstring>
#include <vector>
#include <cstdio>
#include <cstdlib>
#include <functional>
#include <map>
using VkRenderPass=void*;using VkImageView=void*;
#define VK_NULL_HANDLE 0
@FB@
using VkDescriptorSet=uint64_t;using VkDescriptorSetLayout=uint64_t;
struct ProgramLayout{uint64_t sets[4]={1,2,3,4};};
struct VkDescriptorImageInfo{uint64_t imageView,sampler,imageLayout;};
struct VkDescriptorBufferInfo{uint64_t buffer,offset,range;};
struct VkWriteDescriptorSet{uint32_t dstBinding,descriptorType;VkDescriptorBufferInfo* pBufferInfo;VkDescriptorImageInfo* pImageInfo;uint64_t dstSet;};
uint64_t id=0;
uint64_t descriptor_set(uint64_t){return ++id;}
@SET@
int main(){
FramebufferKey f{},g{}; f.count=g.count=1;g.views[1]=&f;assert(!(f<g)&&!(g<f));g.views[0]=&g;assert((f<g)!=(g<f));
ProgramLayout l;
std::map<std::vector<uint64_t>,uint64_t> known;
VkDescriptorBufferInfo b[16]{};
VkDescriptorImageInfo im[16]{};
for(unsigned i=0;i<100000;i++){
if(i%1000==0){++g_set_generation;g_set_used=0;g_set_arena.clear();known.clear();}
auto& d=g_sets;d.writes.clear();d.set_index.clear();
l.sets[0]=1+(i/15)%2;
std::vector<uint64_t> keys[4];
for(unsigned j=0;j<16;j++){
unsigned k=j%4;
if(k==3&&i%3==0)continue;
uint64_t x=(i/(j+1))%8;
b[j]={33,x,16};im[j]={44,x,1};
keys[k].push_back(x);d.set_index.push_back(k);
d.writes.push_back({j,0,k%2?nullptr:&b[j],k%2?&im[j]:nullptr,0});
}
resolve_sets(l);unsigned writes=0;
for(int k=0;k<4;k++){
auto& v=keys[k];if(v.empty()){assert(!d.sets[k]);continue;}
v.push_back(l.sets[k]);v.push_back(k);
auto [it,fresh]=known.emplace(v,d.sets[k]);assert(it->second==d.sets[k]);if(fresh)writes+=4;
}
assert(d.writes.size()==writes);
for(auto& w:d.writes)assert(w.dstSet==d.sets[w.dstBinding%4]);
}
printf("%llu sets, %llu recent\n",(unsigned long long)id,(unsigned long long)recent_hits);
}
"""
with TemporaryDirectory() as folder:
    source = Path(folder) / 'test.cpp'
    binary = Path(folder) / 'test'
    source.write_text(test.replace('@FB@', fb).replace('@SET@', resolver))
    run(['g++', '-std=c++20', '-O2', str(source), '-o', str(binary)], check=True)
    def check(enabled):
        result = check_output([str(binary)], env=dict(os.environ, NX_RECENT_SETS=enabled), text=True)
        print(result.strip())
        return int(result.split()[0]), int(result.split()[2])
    baseline, off = check('0')
    optimized, hits = check('1')
    assert baseline == optimized and off == 0 and hits > 0
