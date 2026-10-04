// Exact Playtest candidate. UE4SS's shared ProcessEvent callbacks avoid detouring
// AS functions with Func=0 and do not overlap the existing unlock Mod's detours.
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <bcrypt.h>
#ifdef FD_SCENE_TEST
#include "fixture_sdk.h"
#else
#include <Unreal/Hooks/Hooks.hpp>
#include <Unreal/UObject.hpp>
#include <MinHook.h>
#endif
#include <array>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <string>
#include <stdexcept>
#include <initializer_list>
#include <algorithm>
#include <vector>

namespace U=RC::Unreal;
namespace H=RC::Unreal::Hook;
static constexpr const char* EXE_HASH="290760a7b8c57d4a841fb3484f3159aec8f3164cb9a797e185c60f851b51f57d";
static HMODULE module;
static std::wstring folder;
static uintptr_t image;
static H::GlobalCallbackId pre_id{},post_id{};
static bool ready;
static unsigned long long scoped_count{},move_count{};
static unsigned long long selection_count{};
static unsigned long long visual_count{};
static const char* error="not_initialized";
static uint64_t creation;
enum Slot { ManagerClass,GroupClass,Manager,Camera,Pawn,Kismet,Tick,Click,VRLeft,VRRight,GetPawnLocation,GetCameraRotation,SetLocation,Trace,TargetLocation,PoseClass,ImageClass,GetWidgetParent,GetVisibility,SetVisibility,Count };
static std::array<uintptr_t,Count> slots{};
#ifdef FD_SCENE_TEST
static uintptr_t fixture_table;
static uintptr_t fixture_selection_code;
static uintptr_t object_table() {return fixture_table;}
#else
static uintptr_t object_table() { return image+0xb46f240; }
#endif

static bool readable(uintptr_t p,size_t size) {
    MEMORY_BASIC_INFORMATION m{};
    if(!p || !size || !VirtualQuery(reinterpret_cast<void*>(p),&m,sizeof(m)) || m.State!=MEM_COMMIT || (m.Protect&(PAGE_GUARD|PAGE_NOACCESS)))return false;
    return p+size>=p && p+size<=reinterpret_cast<uintptr_t>(m.BaseAddress)+m.RegionSize;
}
template<class T> static T load(uintptr_t p) { T v{};if(readable(p,sizeof(v)))std::memcpy(&v,reinterpret_cast<void*>(p),sizeof(v));return v; }
// Exact executable GUObjectArray layout, confirmed with read-only inspection.
// Record identity includes the serial so recycled addresses are never restored.
struct Identity { uintptr_t pointer{}; int32_t index{},serial{}; };
static Identity identity(uintptr_t p) {
    if(!readable(p,40))return {};
    if(load<uint32_t>(p+8)&0x18000u)return {}; // RF_BeginDestroyed | RF_FinishDestroyed
    int32_t index=load<int32_t>(p+12),count=load<int32_t>(object_table()+20);
    if(index<0 || index>=count || count>2000000)return {};
    uintptr_t chunks=load<uintptr_t>(object_table()),chunk=load<uintptr_t>(chunks+(index/65536)*8);
    uintptr_t item=chunk+(index%65536)*24;
    if(load<uintptr_t>(item+8)!=p)return {};
    return {p,index,load<int32_t>(item+16)};
}
static bool live(Identity id) {auto now=identity(id.pointer);return now.pointer && now.index==id.index && now.serial==id.serial;}
static bool object(uintptr_t p) {return identity(p).pointer!=0;}
static std::array<Identity,3> actors{};
struct SelectionCard {Identity card,lock,mask;};
static std::vector<SelectionCard> selection_cards;
static DWORD binding_thread;
static bool derives(uintptr_t p,uintptr_t cls) {
    if(!object(p) || !cls)return false;
    uintptr_t type=load<uintptr_t>(p+16);
    for(unsigned i=0;i<32&&object(type);i++){if(type==cls)return true;type=load<uintptr_t>(type+0x40);}
    return false;
}
static bool scene_owned_card(uintptr_t p) {
    if(!ready || !derives(p,slots[PoseClass]) || !readable(p,0x4f3) || (load<uint32_t>(p+8)&0x10u))return false;
    auto id=load<int32_t>(p+0x368);
    if(id<0 || id>1000000 || load<unsigned char>(p+0x4f2)!=0 || load<unsigned char>(p+0x4f1)!=0 || load<unsigned char>(p+0x4f0)>1)return false;
    struct RoomArray{uintptr_t data;int32_t num,max;};auto rooms=load<RoomArray>(p+0x4e0);
    if(rooms.num<=0 || rooms.num>128 || rooms.max<rooms.num || !readable(rooms.data,rooms.num))return false;
    for(int i=0;i<rooms.num;i++)if(load<unsigned char>(rooms.data+i)==1)return false; // All-scenes cards have no scene lock.
    return true;
}
static bool unlock_scene_card(uintptr_t p,int32_t original_result) {
    if(!scene_owned_card(p) || original_result!=load<int32_t>(p+0x368) || load<unsigned char>(p+0x4f0)!=1)return false;
    *reinterpret_cast<unsigned char*>(p+0x4f0)=0;
    ++selection_count;return true;
}
static void invoke(uintptr_t object,uintptr_t function,void* params);
static thread_local bool changing_visual;
struct Appearance {Identity card,group,lock,mask;int32_t card_id;unsigned char lock_visibility,mask_visibility;};
static std::vector<Appearance> appearances;
struct VisualScope {VisualScope(){changing_visual=true;}~VisualScope(){changing_visual=false;}};
static bool visual_functions() {return object(slots[GetWidgetParent])&&object(slots[GetVisibility])&&object(slots[SetVisibility]);}
static uintptr_t parent_of(uintptr_t p) {uintptr_t parent{};invoke(p,slots[GetWidgetParent],&parent);return parent;}
static unsigned char visibility_of(uintptr_t p) {unsigned char value=255;invoke(p,slots[GetVisibility],&value);return value;}
static void visibility_to(uintptr_t p,unsigned char value) {invoke(p,slots[SetVisibility],&value);}
static void restore_appearance(const Appearance& a) {
    // Identity and parent checks prevent writes into recycled objects or a new tree.
    if(!visual_functions() || !live(a.card) || !live(a.group))return;
    if(live(a.lock)&&parent_of(a.lock.pointer)==a.group.pointer&&visibility_of(a.lock.pointer)==2)visibility_to(a.lock.pointer,a.lock_visibility);
    if(live(a.mask)&&parent_of(a.mask.pointer)==a.group.pointer&&visibility_of(a.mask.pointer)==2)visibility_to(a.mask.pointer,a.mask_visibility);
}
static void restore_card_visual(uintptr_t p) {
    if(changing_visual)return;
    VisualScope scope;
    for(auto it=appearances.begin();it!=appearances.end();) {
        if(it->card.pointer==p){restore_appearance(*it);it=appearances.erase(it);}else ++it;
    }
}
static void restore_all_visuals() {
    if(changing_visual)return;
    VisualScope scope;
    for(const auto& a:appearances)restore_appearance(a);
    appearances.clear();
}
static void maintain_card_visual(const SelectionCard& entry) {
    if(changing_visual)return;
    VisualScope scope;
    uintptr_t p=entry.card.pointer,group{};
    bool eligible=visual_functions()&&live(entry.card)&&scene_owned_card(p);
    if(eligible) {
        group=load<uintptr_t>(p+0x338);
        eligible=object(group)&&live(entry.lock)&&live(entry.mask)&&entry.lock.pointer!=entry.mask.pointer
            &&load<uintptr_t>(p+0x630)==entry.lock.pointer
            &&derives(entry.lock.pointer,slots[ImageClass])&&derives(entry.mask.pointer,slots[ImageClass])
            &&parent_of(entry.lock.pointer)==group&&parent_of(entry.mask.pointer)==group&&visibility_of(group)==0;
    }
    auto found=std::find_if(appearances.begin(),appearances.end(),[p](const Appearance& a){return a.card.pointer==p;});
    if(found!=appearances.end() && (!eligible || !live(found->card) || !live(found->group) || !live(found->lock) || !live(found->mask) || found->card.serial!=entry.card.serial
        || found->card_id!=load<int32_t>(p+0x368) || found->group.pointer!=group
        || found->lock.pointer!=entry.lock.pointer || found->lock.serial!=entry.lock.serial
        || found->mask.pointer!=entry.mask.pointer || found->mask.serial!=entry.mask.serial)) {
        restore_appearance(*found);appearances.erase(found);found=appearances.end();
    }
    if(!eligible)return;
    unsigned char lock=visibility_of(entry.lock.pointer),mask=visibility_of(entry.mask.pointer);
    if(lock>4 || mask>4)return;
    if(found==appearances.end()) {
        if(lock==2&&mask==2)return;
        appearances.push_back({entry.card,identity(group),entry.lock,entry.mask,load<int32_t>(p+0x368),lock,mask});
        ++visual_count;
    }
    // Keep the group, scene text, and original scene icons visible.
    if(lock!=2)visibility_to(entry.lock.pointer,2);
    if(mask!=2)visibility_to(entry.mask.pointer,2);
}
using SetLockFn=int32_t(__fastcall*)(void*,bool,bool);
static SetLockFn original_set_lock;
static uintptr_t selection_target;
static char selection_error[96];
static bool selection_failure(const char* stage,int code) {
    std::snprintf(selection_error,sizeof(selection_error),"selection_%s_%u",stage,static_cast<unsigned>(code));
    error=selection_error;return false;
}
static int32_t __fastcall set_lock(void* self,bool no_owned,bool experience) {
    if(GetCurrentThreadId()!=binding_thread)return original_set_lock(self,no_owned,experience);
    restore_card_visual(reinterpret_cast<uintptr_t>(self));
    int32_t result=original_set_lock(self,no_owned,experience);
    uintptr_t p=reinterpret_cast<uintptr_t>(self);
    bool unlocked=!no_owned&&!experience&&unlock_scene_card(p,result);
    if(ready&&!changing_visual)for(const auto& entry:selection_cards)if(entry.card.pointer==p){maintain_card_visual(entry);break;}
    if(unlocked)return -1;
    return result;
}
static bool install_selection() {
    if(selection_target)return true;
#ifdef FD_SCENE_TEST
    uintptr_t target=fixture_selection_code;
#else
    uintptr_t target=image+0x632f5a0;
#endif
    static constexpr unsigned char fingerprint[]={0x48,0x89,0x5c,0x24,0x10,0x48,0x89,0x74,0x24,0x18,0x57,0x48,0x83,0xec,0x70,0x88,0x91,0xf2,0x04,0x00,0x00,0x48,0x8b,0xf1,0x44,0x88,0x81,0xf1,0x04,0x00,0x00,0x84};
    if(!readable(target,sizeof(fingerprint)))return selection_failure("unreadable",0);
    if(std::memcmp(reinterpret_cast<void*>(target),fingerprint,sizeof(fingerprint)))return selection_failure("fingerprint",0);
    auto init=MH_Initialize();if(init!=MH_OK&&init!=MH_ERROR_ALREADY_INITIALIZED)return selection_failure("initialize",init);
    auto created=MH_CreateHook(reinterpret_cast<void*>(target),reinterpret_cast<void*>(&set_lock),reinterpret_cast<void**>(&original_set_lock));
    if(created!=MH_OK)return selection_failure("create",created);
    auto enabled=MH_EnableHook(reinterpret_cast<void*>(target));
    if(enabled!=MH_OK){MH_RemoveHook(reinterpret_cast<void*>(target));original_set_lock=nullptr;return selection_failure("enable",enabled);}
    selection_target=target;return true;
}
static void clear_card_context(uintptr_t context) {
    if(changing_visual)return;
    auto found=std::lower_bound(selection_cards.begin(),selection_cards.end(),context,[](const SelectionCard& entry,uintptr_t p){return entry.card.pointer<p;});
    if(found==selection_cards.end() || found->card.pointer!=context)return;
    if(!live(found->card)){restore_card_visual(context);return;}
    if(!readable(context+0x4f0,3))return;
    unsigned char flags[3]{};std::memcpy(flags,reinterpret_cast<void*>(context+0x4f0),3);
    if(flags[0]==1&&flags[1]==0&&flags[2]==0)unlock_scene_card(context,load<int32_t>(context+0x368));
    maintain_card_visual(*found);
}
static bool parameter_layout(uintptr_t fn,std::initializer_list<std::pair<uint32_t,uint32_t>> expected) {
    uintptr_t field=load<uintptr_t>(fn+0x50);
    for(auto [offset,size]:expected){
        if(!readable(field,0x4c) || load<uint32_t>(field+0x30)!=1 || load<uint32_t>(field+0x34)!=size || load<uint32_t>(field+0x48)!=offset)return false;
        field=load<uintptr_t>(field+0x18);
    }
    return field==0;
}
static void log(const char* text) {
    FILE* f=nullptr;auto path=folder+L"\\scene-native.log";
    if(_wfopen_s(&f,path.c_str(),L"ab")!=0)return;
    std::fprintf(f,"%s\r\n",text);std::fclose(f);
}
static bool hash_file(const wchar_t* path,char out[65]) {
    BCRYPT_ALG_HANDLE alg{};BCRYPT_HASH_HANDLE h{};DWORD size{},got{};std::vector<unsigned char> state;std::array<unsigned char,32> digest{};
    HANDLE file=CreateFileW(path,GENERIC_READ,FILE_SHARE_READ|FILE_SHARE_WRITE|FILE_SHARE_DELETE,nullptr,OPEN_EXISTING,0,nullptr);
    bool ok=false;
    if(file==INVALID_HANDLE_VALUE)return false;
    if(BCryptOpenAlgorithmProvider(&alg,BCRYPT_SHA256_ALGORITHM,nullptr,0)<0)goto done;
    if(BCryptGetProperty(alg,BCRYPT_OBJECT_LENGTH,reinterpret_cast<PUCHAR>(&size),sizeof(size),&got,0)<0)goto done;
    state.resize(size);
    if(BCryptCreateHash(alg,&h,state.data(),size,nullptr,0,0)<0)goto done;
    {std::array<unsigned char,65536> b{};DWORD n{};for(;;){if(!ReadFile(file,b.data(),static_cast<DWORD>(b.size()),&n,nullptr))goto done;if(!n)break;if(BCryptHashData(h,b.data(),n,0)<0)goto done;}}
    if(BCryptFinishHash(h,digest.data(),32,0)<0)goto done;
    for(unsigned i=0;i<32;i++)std::sprintf(out+i*2,"%02x",digest[i]);out[64]=0;ok=true;
done:if(h)BCryptDestroyHash(h);if(alg)BCryptCloseAlgorithmProvider(alg,0);CloseHandle(file);return ok;
}
static void status() {
    FILE* f=nullptr;auto path=folder+L"\\scene-status.txt";
    if(_wfopen_s(&f,path.c_str(),L"wb")!=0)return;
    std::fprintf(f,"FD_SCENE_1 %lu %llx %u %llu %llu %s\n",GetCurrentProcessId(),creation,ready?1u:0u,scoped_count,move_count,error);std::fclose(f);
}
static uintptr_t preview(uintptr_t manager) {
    // Playtest VR derives A_VR_HPreviewManager and A_VR_PreviewGroup from
    // these exact base classes; their inherited fields retain the same layout.
    if(!live(actors[0]) || !derives(manager,slots[ManagerClass]))return 0;
    uintptr_t p=load<uintptr_t>(manager+0x2f0);
    return derives(p,slots[GroupClass]) && readable(p+0x311,2)?p:0;
}
struct Frame {uintptr_t context,function;Identity preview;unsigned char color;};
static thread_local std::vector<Frame> frames;
static thread_local bool moving;
static void move_free(uintptr_t manager,bool force=false);
static void pre(H::TCallbackIterationData<void>&,U::UObject* context,U::UFunction* fn,void*) {
    if(!ready || GetCurrentThreadId()!=binding_thread)return;
    uintptr_t f=reinterpret_cast<uintptr_t>(fn),c=reinterpret_cast<uintptr_t>(context);
    clear_card_context(c); // Exact cached pose widgets only; retain ownership and visual widgets.
    if(f!=slots[Click] && f!=slots[VRLeft] && f!=slots[VRRight])return;
    if(c!=slots[Manager])return;
    move_free(c,true); // GetPosition submits CharacterList[0], so synchronize before confirmation.
    uintptr_t p=preview(c);
    if(!p)return;
    auto id=identity(p);auto color=load<unsigned char>(p+0x312);
    if(color>1 || load<unsigned char>(p+0x311)>1)return;
    frames.push_back({c,f,id,color});
    // CanSelectPos, VR UI hit checks, original requests and visual materials stay intact.
    *reinterpret_cast<unsigned char*>(p+0x312)=0;
    ++scoped_count;
}
static void invoke(uintptr_t object,uintptr_t function,void* params) {
    reinterpret_cast<U::UObject*>(object)->ProcessEvent(reinterpret_cast<U::UFunction*>(function),params);
}
struct Vec {double x,y,z;};
static bool finite(Vec v){return std::isfinite(v.x)&&std::isfinite(v.y)&&std::isfinite(v.z)&&std::abs(v.x)<1e8&&std::abs(v.y)<1e8&&std::abs(v.z)<1e8;}
static void put(unsigned char* buf,size_t at,const void* p,size_t n){std::memcpy(buf+at,p,n);}
static void move_free(uintptr_t manager,bool force) {
    if(moving)return;
    uintptr_t p=preview(manager);if(!p)return;
    // The 3 m camera-facing fallback is for the exact Desktop pair only.
    // VR subclasses already move CharacterList to VRPosition (or Target when
    // snapped); GetPosition submits that visible character transform. Preserve
    // those coordinates on Tick and confirmation rather than re-anchoring them.
    if(load<uintptr_t>(manager+16)!=slots[ManagerClass] || load<uintptr_t>(p+16)!=slots[GroupClass])return;
    unsigned char location=load<unsigned char>(manager+0x820),locked=load<unsigned char>(manager+0x854);
    if(location>2 || locked>1 || (location==0 && !locked))return;
    if(!locked && (load<unsigned char>(manager+0x9fa)||load<unsigned char>(manager+0x9fb)))return;
    if(!live(actors[2]) || !live(actors[1]) || !object(slots[Kismet]))return;
    struct Members {uintptr_t data;int32_t num,max;};
    Members members=load<Members>(p+0x2c8);
    if(members.num<1 || members.num>32 || members.max<members.num || members.max>10000 || !readable(members.data,members.num*8))return;
    static uint64_t last;static Identity last_preview;static double ground_z;static bool ground;
    auto current=identity(p);
    if(current.pointer!=last_preview.pointer || current.serial!=last_preview.serial){last_preview=current;ground=false;last=0;}
    moving=true;
    struct FinishMove{~FinishMove(){moving=false;}} finish;
    Vec origin{},rot{};invoke(slots[Pawn],slots[GetPawnLocation],&origin);invoke(slots[Camera],slots[GetCameraRotation],&rot);
    if(!finite(origin)||!finite(rot))return;
    const double yaw=rot.y*3.14159265358979323846/180.0;
    Vec start{origin.x+300*std::cos(yaw),origin.y+300*std::sin(yaw),origin.z+100};
    Vec end{start.x,start.y,origin.z-600};
    // Reflected parameter offsets and HitResult.ImpactPoint verified in the current game.
    uint64_t now=GetTickCount64();
    if(force || !last || now-last>=50){
        alignas(16) unsigned char trace[400]{};std::array<uintptr_t,34> ignored{slots[Pawn],p};
        int32_t num=2;
        for(int32_t i=0;i<members.num;i++){auto actor=load<uintptr_t>(members.data+i*8);if(object(actor))ignored[num++]=actor;}
        struct Array{uintptr_t data;int32_t num,max;} arr{reinterpret_cast<uintptr_t>(ignored.data()),num,num};
        put(trace,0,&p,8);put(trace,8,&start,24);put(trace,32,&end,24);put(trace,64,&arr,16);trace[344]=1;
        invoke(slots[Kismet],slots[Trace],trace);last=now;
        if(!trace[384]){ground=false;return;} // No floor: retain the existing preview.
        Vec hit{};std::memcpy(&hit,trace+88+0x28,24);
        if(!finite(hit)){ground=false;return;}ground_z=hit.z;ground=true;
    }
    if(!ground)return;
    Vec point{start.x,start.y,ground_z};
    if(!finite(point) || preview(manager)!=p)return;
    alignas(16) unsigned char args[304]{};put(args,0,&point,24);args[288]=1;
    invoke(p,slots[SetLocation],args);if(!args[289])return;
    uintptr_t target=load<uintptr_t>(p+0x2c0);
    if(!object(target))return;
    Vec target_point{};invoke(target,slots[TargetLocation],&target_point);if(!finite(target_point))return;
    for(int32_t i=0;i<members.num;i++){
        auto actor=load<uintptr_t>(members.data+i*8);if(!object(actor))continue;
        std::memset(args,0,sizeof(args));put(args,0,&target_point,24);args[288]=1;invoke(actor,slots[SetLocation],args);
    }
    ++move_count;
}
static void post(H::TCallbackIterationData<void>&,U::UObject* context,U::UFunction* fn,void*) {
    if(!ready || GetCurrentThreadId()!=binding_thread)return;
    uintptr_t c=reinterpret_cast<uintptr_t>(context),f=reinterpret_cast<uintptr_t>(fn);
    clear_card_context(c);
    if(!frames.empty() && frames.back().context==c && frames.back().function==f){
        Frame frame=frames.back();frames.pop_back();
        if(live(frame.preview))*reinterpret_cast<unsigned char*>(frame.preview.pointer+0x312)=frame.color;
    }
    if(f==slots[Tick] && c==slots[Manager])move_free(c);
}
extern "C" __declspec(dllexport) int scene_init(void*) {
    if(module){status();return 0;}
    HMODULE pin{};GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS|GET_MODULE_HANDLE_EX_FLAG_PIN,reinterpret_cast<LPCWSTR>(&scene_init),&pin);module=pin;
    wchar_t file[32768]{};GetModuleFileNameW(module,file,32768);folder=file;folder.resize(folder.find_last_of(L'\\'));
    FILETIME a{},b{},d{},e{};GetProcessTimes(GetCurrentProcess(),&a,&b,&d,&e);creation=(uint64_t(a.dwHighDateTime)<<32)|a.dwLowDateTime;
    GetModuleFileNameW(nullptr,file,32768);image=reinterpret_cast<uintptr_t>(GetModuleHandleW(nullptr));
    std::wstring executable=file;
    char hash[65]{};
    if(!hash_file(file,hash)||std::strcmp(hash,EXE_HASH)){error="unsupported_executable";status();return 0;}
    auto cache=executable.substr(0,executable.find_last_of(L'\\'))+L"\\..\\..\\Content\\Paks\\Pak02.pak";
    if(!hash_file(cache.c_str(),hash)||std::strcmp(hash,"1bd834d1bd5992e8c65436b21687527a53c3ad2e58aa7651e877a876738978ea")){error="unsupported_cache";status();return 0;}
    HMODULE runtime=GetModuleHandleW(L"UE4SS.dll");
    if(!runtime || !GetModuleFileNameW(runtime,file,32768) || !hash_file(file,hash) || std::strcmp(hash,"fe439e413adeb048b38243a0e3ea878459b7f879237e20b56845ea121f5316e5")){error="unsupported_ue4ss";status();return 0;}
    error="waiting_for_bind";status();return 0;
}
extern "C" __declspec(dllexport) int scene_bind(void*) {
    if(!module || !std::strncmp(error,"unsupported_",12))return 0;
    FILE* file=nullptr;auto path=folder+L"\\scene-bind.txt";
    if(_wfopen_s(&file,path.c_str(),L"rb")!=0){restore_all_visuals();selection_cards.clear();ready=false;error="invalid_bind";status();return 0;}
    char magic[32]{};unsigned long pid{};unsigned long long stamp{};unsigned count{};
    std::array<uintptr_t,Count> next{};bool ok=std::fscanf(file,"%31s %lu %llx %u",magic,&pid,&stamp,&count)==4 && !std::strcmp(magic,"FD_SCENE_2")&&pid==GetCurrentProcessId()&&stamp==creation&&count==Count;
    if(ok)for(auto& p:next){unsigned long long value{};if(std::fscanf(file,"%llx",&value)!=1){ok=false;break;}p=static_cast<uintptr_t>(value);}
    std::fclose(file);
    if(ok)for(unsigned i=0;i<Count;i++){if(i==Manager||i==Camera||i==Pawn)continue;if(!object(next[i])){ok=false;break;}}
    if(!ok){restore_all_visuals();selection_cards.clear();ready=false;error="invalid_bind";status();return 0;}
    if(!parameter_layout(next[GetPawnLocation],{{0,24}}) || !parameter_layout(next[GetCameraRotation],{{0,24}}) || !parameter_layout(next[TargetLocation],{{0,24}})
        || !parameter_layout(next[SetLocation],{{0,24},{24,1},{32,256},{288,1},{289,1}})
        || !parameter_layout(next[Trace],{{0,8},{8,24},{32,24},{56,1},{57,1},{64,16},{80,1},{88,256},{344,1},{348,16},{364,16},{380,4},{384,1}})
        || !parameter_layout(next[GetWidgetParent],{{0,8}}) || !parameter_layout(next[GetVisibility],{{0,1}}) || !parameter_layout(next[SetVisibility],{{0,1}})){
        restore_all_visuals();selection_cards.clear();ready=false;error="unsupported_layout";status();return 0;
    }
    if(slots!=next){restore_all_visuals();selection_cards.clear();}
    slots=next;
    actors={identity(slots[Manager]),identity(slots[Camera]),identity(slots[Pawn])};
    // Login/loading worlds must never enable a global hook without a local scene.
    if(!live(actors[0]) || !live(actors[1]) || !live(actors[2]) || !derives(slots[Manager],slots[ManagerClass])){
        restore_all_visuals();ready=false;selection_cards.clear();error="idle";status();return 0;
    }
    binding_thread=GetCurrentThreadId();
    static bool selection_failed;
    if(!selection_failed && !install_selection()){
        log(error);selection_failed=true;
        log("native selection detour unavailable; using exact local pose-widget state guard");
    }
    if(!pre_id){
        try{
            pre_id=H::RegisterProcessEventPreCallback(pre,{false,false,L"FDExperimentAnywhere",L"confirm_scope"});
            post_id=H::RegisterProcessEventPostCallback(post,{false,false,L"FDExperimentAnywhere",L"restore_and_position"});
            if(!pre_id||!post_id)throw std::runtime_error("callback_registration_failed");
        }catch(...){if(pre_id)H::UnregisterCallback(pre_id);if(post_id)H::UnregisterCallback(post_id);pre_id=post_id=0;error="callback_registration_failed";status();return 0;}
        log("shared ProcessEvent callbacks registered; original signed cache and visual path retained");
    }
    ready=true;error="ready";status();return 0;
}
extern "C" __declspec(dllexport) int scene_probe(void*) {status();return 0;}
extern "C" __declspec(dllexport) int scene_refresh(void*) {
    if(!ready || GetCurrentThreadId()!=binding_thread)return 0;
    FILE* f=nullptr;auto path=folder+L"\\scene-selection.txt";
    if(_wfopen_s(&f,path.c_str(),L"rb")!=0){restore_all_visuals();selection_cards.clear();return 0;}
    char magic[32]{};unsigned long pid{};unsigned long long stamp{};unsigned count{};
    bool ok=std::fscanf(f,"%31s %lu %llx %u",magic,&pid,&stamp,&count)==4&&!std::strcmp(magic,"FD_SCENE_2")&&pid==GetCurrentProcessId()&&stamp==creation&&count<=2048;
    std::vector<SelectionCard> cards;
    if(ok)for(unsigned i=0;i<count;i++){
        unsigned long long p{},lock{},mask{};
        if(std::fscanf(f,"%llx %llx %llx",&p,&lock,&mask)!=3){ok=false;break;}
        if(derives(static_cast<uintptr_t>(p),slots[PoseClass]))cards.push_back({identity(static_cast<uintptr_t>(p)),identity(static_cast<uintptr_t>(lock)),identity(static_cast<uintptr_t>(mask))});
    }
    std::fclose(f);
    if(!ok){restore_all_visuals();selection_cards.clear();return 0;}
    // Restore departed widgets while their original identities are still available.
    for(auto it=appearances.begin();it!=appearances.end();) {
        bool present=std::any_of(cards.begin(),cards.end(),[&](const SelectionCard& entry){return entry.card.pointer==it->card.pointer&&entry.card.serial==it->card.serial;});
        if(!present){VisualScope scope;restore_appearance(*it);it=appearances.erase(it);}else ++it;
    }
    selection_cards=std::move(cards);
    std::sort(selection_cards.begin(),selection_cards.end(),[](const SelectionCard& a,const SelectionCard& b){return a.card.pointer<b.card.pointer;});
    selection_cards.erase(std::unique(selection_cards.begin(),selection_cards.end(),[](const SelectionCard& a,const SelectionCard& b){return a.card.pointer==b.card.pointer;}),selection_cards.end());
    for(const auto& entry:selection_cards){auto p=entry.card.pointer;unlock_scene_card(p,load<int32_t>(p+0x368));maintain_card_visual(entry);}
    // Sparse diagnostic I/O, never per-tick and without account/card identifiers.
    path=folder+L"\\scene-selection-count.txt";
    if(_wfopen_s(&f,path.c_str(),L"wb")==0){std::fprintf(f,"FD_SCENE_1 %lu %llx %llu\n",GetCurrentProcessId(),creation,selection_count);std::fclose(f);}
    path=folder+L"\\scene-visual-count.txt";
    if(_wfopen_s(&f,path.c_str(),L"wb")==0){std::fprintf(f,"FD_SCENE_1 %lu %llx %llu\n",GetCurrentProcessId(),creation,visual_count);std::fclose(f);}
    return 0;
}
