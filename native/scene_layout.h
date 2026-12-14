// Runtime capabilities, resolved only when a local preview binding changes.
#ifdef FD_SCENE_TEST
static bool resolve_layout() {
    layout={0x2f0,0x790,0x820,0x854,0x9fa,0x9fb,0x2c0,0x2c8,0x368,0x4e0,0x4f0,0x4f1,0x4f2,0x338,0x630,0x311,0x312};
    layout.manager_card_id=layout.card_data;placement_ready=true;return true;
}
#else
static U::FProperty* scene_property(uintptr_t owner,const wchar_t* name) {
    if(!object(owner))return nullptr;
    for(auto* field:reinterpret_cast<U::UStruct*>(owner)->ForEachPropertyInChain()) {
        if(field && _wcsicmp(field->GetName().c_str(),name)==0)return field;
    }
    return nullptr;
}
template<class T> static bool scene_offset(uintptr_t owner,const wchar_t* name,uint32_t size,uint32_t& out) {
    auto* field=scene_property(owner,name);
    if(!field || !field->IsA(T::StaticClass()) || field->GetArrayDim()!=1 || field->GetElementSize()!=static_cast<int32_t>(size))return false;
    auto offset=field->GetOffset_Internal();
    if(offset<0 || offset>65536 || static_cast<uint32_t>(offset)+size>static_cast<uint32_t>(reinterpret_cast<U::UStruct*>(owner)->GetPropertiesSize()))return false;
    out=static_cast<uint32_t>(offset);return true;
}
static bool scene_bool(uintptr_t owner,const wchar_t* name,uint32_t& out) {
    if(!scene_offset<U::FBoolProperty>(owner,name,1,out))return false;
    auto* property=static_cast<U::FBoolProperty*>(scene_property(owner,name));
    return property->IsNativeBool() && property->GetByteOffset()==0 && property->GetByteMask()==1;
}
static uintptr_t scene_struct(uintptr_t owner,const wchar_t* name,uint32_t& offset) {
    auto* field=scene_property(owner,name);
    if(!field || !field->IsA(U::FStructProperty::StaticClass()) || field->GetArrayDim()!=1)return 0;
    auto* type=static_cast<U::FStructProperty*>(field)->GetStruct().Get();
    if(!type || !object(reinterpret_cast<uintptr_t>(type)) || field->GetElementSize()!=type->GetPropertiesSize())return 0;
    int32_t value=field->GetOffset_Internal();if(value<0 || value>65536)return 0;
    offset=static_cast<uint32_t>(value);return reinterpret_cast<uintptr_t>(type);
}
static bool byte_array(uintptr_t owner,const wchar_t* name,uint32_t& offset) {
    if(!scene_offset<U::FArrayProperty>(owner,name,16,offset))return false;
    auto* inner=static_cast<U::FArrayProperty*>(scene_property(owner,name))->GetInner();
    return inner && inner->GetElementSize()==1 && (inner->IsA(U::FEnumProperty::StaticClass()) || inner->IsA(U::FByteProperty::StaticClass()));
}
static bool executable_code(uintptr_t address,size_t size) {
    MEMORY_BASIC_INFORMATION region{};
    return readable(address,size) && VirtualQuery(reinterpret_cast<void*>(address),&region,sizeof(region))
        &&(region.Protect&(PAGE_EXECUTE|PAGE_EXECUTE_READ|PAGE_EXECUTE_READWRITE|PAGE_EXECUTE_WRITECOPY));
}
static bool private_group_layout(Layout& next) {
    // The named reflected UASFunction ties this introspection to the exact
    // group class. All private values are derived from its compiled methods;
    // no class name guess, global object scan, or old field offset is used.
    uintptr_t as_function=load<uintptr_t>(slots[EnableSelectFunction]+0xe0);
    uintptr_t type=load<uintptr_t>(as_function+0xd0);
    if(!readable(as_function,0x148) || !readable(type,0x1e8) || load<uintptr_t>(type+0x60)!=slots[GroupClass])return false;
    if(load<uint32_t>(as_function+0x20)!=18)return false;
    uintptr_t name=load<uintptr_t>(as_function+0x28);
    if(!readable(name,19)||std::memcmp(reinterpret_cast<void*>(name),"EnableCanSelectPos",19))return false;
    uintptr_t enable=load<uintptr_t>(as_function+0x140);
    if(!executable_code(enable,8))return false;
    const auto* code=reinterpret_cast<const unsigned char*>(enable);
    if(code[0]!=0xc6||code[1]!=0x82||code[6]!=1||code[7]!=0xc3)return false;
    uint32_t select=load<uint32_t>(enable+2);if(select<0x28||select>65536)return false;
    struct ScriptArray{uintptr_t data;int32_t num,max;};
    auto methods=load<ScriptArray>(type+0x1d8),properties=load<ScriptArray>(type+0x70);
    if(methods.num<1||methods.num>512||methods.max<methods.num||methods.max>4096||!readable(methods.data,methods.num*8)
      ||properties.num<1||properties.num>512||properties.max<properties.num||properties.max>4096||!readable(properties.data,properties.num*8))return false;
    uint32_t color{};unsigned matching{};
    static constexpr unsigned char getter[]={0x80,0xba,0,0,0,0,0,0x75,0x0b,0x0f,0xb6,0x82,0,0,0,0,0x41,0x88,0,0xc3,0x41,0xc6,0,0,0xc3};
    for(int32_t i=0;i<methods.num;i++) {
        uintptr_t function=load<uintptr_t>(methods.data+i*8);
        if(!readable(function,0x148)||load<uintptr_t>(function+0xd0)!=type)continue;
        uintptr_t raw=load<uintptr_t>(function+0x140);
        if(!executable_code(raw,sizeof(getter)))continue;
        const auto* bytes=reinterpret_cast<const unsigned char*>(raw);bool equal=true;
        for(size_t at=0;at<sizeof(getter);at++)if((at<2||at>5)&&(at<12||at>15)&&bytes[at]!=getter[at]){equal=false;break;}
        if(!equal||load<uint32_t>(raw+12)!=select)continue;
        color=load<uint32_t>(raw+2);++matching;
    }
    if(matching!=1||color==select||color<0x28||color>65536)return false;
    unsigned seen_select{},seen_color{};
    for(int32_t i=0;i<properties.num;i++) {
        uintptr_t property=load<uintptr_t>(properties.data+i*8);
        if(!readable(property,0x38)||load<uint32_t>(property+0x18)!=0x41||load<uintptr_t>(property+0x20)!=0)continue;
        uint32_t offset=load<uint32_t>(property+0x30);
        if(offset==select)++seen_select;if(offset==color)++seen_color;
    }
    if(seen_select!=1||seen_color!=1)return false;
    next.can_select=select;next.current_color=color;return true;
}
static bool resolve_layout() {
    Layout next{};
    uint32_t pose_data{},relative{};
    uintptr_t card=scene_struct(slots[PoseClass],L"PoseData",pose_data);
    uintptr_t manager_card=scene_struct(slots[ManagerClass],L"CardData",next.card_data);
    if(!card || card!=manager_card)return false;
    if(!scene_offset<U::FObjectProperty>(slots[ManagerClass],L"Preview",8,next.preview)
      ||!scene_bool(slots[ManagerClass],L"isSnappingItem",next.snapping_item)
      ||!scene_bool(slots[ManagerClass],L"isSnappingWall",next.snapping_wall)
      ||!scene_offset<U::FObjectProperty>(slots[GroupClass],L"Target",8,next.target)
      ||!scene_offset<U::FArrayProperty>(slots[GroupClass],L"CharacterList",16,next.characters)
      ||!scene_offset<U::FIntProperty>(card,L"ID",4,relative))return false;
    next.card_id=pose_data+relative;next.manager_card_id=next.card_data+relative;
    if(!byte_array(card,L"CardBelongToRoom",relative) && !byte_array(card,L"RoomTypes",relative))return false;
    next.rooms=pose_data+relative;
    if(!scene_offset<U::FEnumProperty>(card,L"Location",1,relative))return false;
    next.location=next.card_data+relative;
    if(!scene_bool(card,L"LockPosition",relative))return false;
    next.lock_position=next.card_data+relative;
    if(!scene_bool(slots[PoseClass],L"IsLock",next.is_lock)
      ||!scene_bool(slots[PoseClass],L"IsExperience",next.is_experience)
      ||!scene_bool(slots[PoseClass],L"IsNoOwnCard",next.is_no_own)
      ||!scene_offset<U::FObjectProperty>(slots[PoseClass],L"LockGroup",8,next.lock_group)
      ||!scene_offset<U::FObjectProperty>(slots[PoseWidgetClass],L"img_Lock",8,next.img_lock))return false;
    if(next.is_experience!=next.is_lock+1 || next.is_no_own!=next.is_lock+2)return false;
    uint32_t impact{};
    if(!scene_offset<U::FStructProperty>(slots[HitResultClass],L"ImpactPoint",24,impact) || impact!=0x28)return false;
    // Public fields are capabilities, not a game-build identity. Script-private
    // properties are used only if the runtime actually exposes their metadata.
    placement_ready=(scene_bool(slots[GroupClass],L"CanSelectPos",next.can_select)
        &&scene_bool(slots[GroupClass],L"currentColor",next.current_color)) || private_group_layout(next);
    layout=next;return true;
}
#endif
