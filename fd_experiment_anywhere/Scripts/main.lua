-- Independent Playtest scene candidate. The native helper owns the scoped
-- confirmation override; no AngelScript UFunction is invoked or hooked here.
local tag='[FD-ExperimentAnywhere] '
local function log(text) print(tag..tostring(text)..'\n') end
local source=debug.getinfo(1,'S').source:gsub('^@','')
local directory=assert(source:match('^(.*[/\\])'),'Mod script directory unavailable')
local dll=directory..'fd_experiment_anywhere_v04.dll'
local last_report
local function report(text)
    if text~=last_report then last_report=text;log(text) end
end
local function valid(object)
    local okay,result=pcall(function() return object and object:IsValid() end)
    return okay and result==true
end
local function address(object)
    if not valid(object) then return 0 end
    local okay,result=pcall(function() return object:GetAddress() end)
    if okay and type(result)=='number' and result>0 and result==math.floor(result) then return result end
    return 0
end
local function actual(object)
    if not valid(object) then return false end
    local okay,name=pcall(function() return object:GetFullName() end)
    return okay and type(name)=='string' and not name:find('Default__',1,true)
end
local function world_of(object)
    if not valid(object) then return nil end
    local okay,world=pcall(function() return object:GetWorld() end)
    if okay and valid(world) then return world end
end
local function load(symbol)
    local okay,fn,problem=pcall(package.loadlib,dll,symbol)
    if okay and type(fn)=='function' then return fn end
    return nil,okay and problem or fn
end
if type(package)~='table' or type(package.loadlib)~='function'
    or type(LoopAsync)~='function' or type(ExecuteInGameThread)~='function'
    or type(StaticFindObject)~='function' or type(FindAllOf)~='function' then
    report('DISABLED: required UE4SS/native loading APIs unavailable');return
end
local initialize,bind,probe,refresh,initial
local stopped=false
local identity
local function status(native)
    -- The synchronous helper must create this call's response. An old ready
    -- file must never satisfy initialization or bind if native status I/O fails.
    local status_path=directory..'scene-status.txt'
    local previous=io.open(status_path,'rb')
    if previous then
        previous:close()
        local removed,why=os.remove(status_path)
        if not removed then return nil,'old native status removal failed: '..tostring(why) end
    end
    local okay,problem=pcall(native)
    if not okay then return nil,'native call failed: '..tostring(problem) end
    local stream=io.open(status_path,'rb')
    if not stream then return nil,'native status missing' end
    local data=stream:read('*a');stream:close()
    local pid,created,ready,confirm,moves,reason=(data or ''):match(
        '^FD_SCENE_1 (%d+) (%x+) ([01]) (%d+) (%d+) ([%w_]+)%s*$')
    if not pid or tonumber(pid)<1 then return nil,'native status invalid' end
    local token=pid..':'..created:lower()
    if identity and token~=identity then return nil,'native process identity changed' end
    identity=token
    return {pid=pid,created=created,ready=ready=='1',reason=reason,
        confirmations=tonumber(confirm),moves=tonumber(moves)}
end
local function load_native()
    if initial then return true end
    local load_error,bind_error,probe_error,refresh_error
    initialize,load_error=load('scene_init')
    bind,bind_error=load('scene_bind')
    probe,probe_error=load('scene_probe')
    refresh,refresh_error=load('scene_refresh')
    if not initialize or not bind or not probe or not refresh then
        stopped=true
        report('DISABLED: native helper unavailable: '..tostring(load_error or bind_error or probe_error or refresh_error))
        return false
    end
    local current,problem=status(initialize)
    if not current or (current.reason~='waiting_for_bind' and current.reason~='ready') then
        stopped=true;report('DISABLED: '..tostring(problem or current.reason));return false
    end
    initial=current
    return true
end
local paths={
    '/Script/Angelscript.A_ClientHPreviewManager',
    '/Script/Angelscript.A_ClientHPreviewGroup',
    false,false,false,
    '/Script/Engine.Default__KismetSystemLibrary',
    '/Script/Angelscript.A_ClientHPreviewManager:ReceiveTick',
    '/Script/Angelscript.A_ClientHPreviewManager:InpActEvt_LeftMouseButton_K2Node_InputKeyEvent_12',
    '/Script/Angelscript.A_ClientHPreviewManager:InpActEvt_IA_Click_Trigger_Left_K2Node_EnhancedInputActionEvent_0',
    '/Script/Angelscript.A_ClientHPreviewManager:InpActEvt_IA_Click_Trigger_Right_K2Node_EnhancedInputActionEvent_1',
    '/Script/Engine.Actor:K2_GetActorLocation',
    '/Script/Engine.PlayerCameraManager:GetCameraRotation',
    '/Script/Engine.Actor:K2_SetActorLocation',
    '/Script/Engine.KismetSystemLibrary:LineTraceSingle',
    '/Script/Engine.SceneComponent:K2_GetComponentLocation',
    '/Script/Paralogue.SelectMoodPoseUIBase',
    '/Script/UMG.Image',
    '/Script/UMG.Widget:GetParent',
    '/Script/UMG.Widget:GetVisibility',
    '/Script/UMG.Widget:SetVisibility',
}
local slots,functions={},{}
local static_ready=false
local published
local published_selection
local selection_refreshed_at
local selection_refresh_error
local selection_reported=false
local native_ready=false
local entries={}
local child_bindings={}
local stable_token,stable_count
local function objects(class)
    local now=os.time()
    local entry=entries[class]
    local lifetime=entry and next(entry.objects)==nil and 1 or 2
    if entry and now>=entry.time and now-entry.time<lifetime then
        local alive=true
        for _,object in pairs(entry.objects) do if not valid(object) then alive=false;break end end
        if alive then return entry.objects end
    end
    local okay,list=pcall(FindAllOf,class)
    if not okay or type(list)~='table' then entries[class]=nil;return nil end
    entries[class]={time=now,objects=list}
    return list
end
local function resolve()
    if static_ready then return true end
    for index,path in ipairs(paths) do
        if path and not valid(slots[index]) then
            local okay,object=pcall(StaticFindObject,path)
            if not okay or not valid(object) then return false,path end
            slots[index]=object
        end
    end
    local extra={library='/Script/Engine.Default__GameplayStatics',
        pawn='/Script/Engine.GameplayStatics:GetPlayerPawn',
        camera='/Script/Engine.GameplayStatics:GetPlayerCameraManager',
        group_class='/Script/UMG.CanvasPanel',
        child_count='/Script/UMG.PanelWidget:GetChildrenCount',
        child_at='/Script/UMG.PanelWidget:GetChildAt'}
    for key,path in pairs(extra) do
        local okay,object=pcall(StaticFindObject,path)
        if not okay or not valid(object) then return false,path end
        functions[key]=object
    end
    static_ready=true
    return true
end
local function publish(manager,camera,pawn)
    if not initial then return not manager,'native helper not loaded' end
    local values={}
    for index=1,20 do values[index]=address(slots[index]) end
    values[3],values[4],values[5]=address(manager),address(camera),address(pawn)
    local payload=string.format('FD_SCENE_2 %s %s 20\n',initial.pid,initial.created)
    for _,value in ipairs(values) do payload=payload..string.format('%x\n',value) end
    if payload==published then return true end
    -- Windows rename cannot replace an existing file. Publish a closed complete
    -- temporary file; the helper reads only in the synchronous bind call below.
    local temporary=directory..'scene-bind.pending'
    local stream,problem=io.open(temporary,'wb')
    if not stream then return false,'bind file unavailable: '..tostring(problem) end
    local wrote=stream:write(payload);local closed=stream:close()
    if not wrote or not closed then return false,'bind file incomplete' end
    os.remove(directory..'scene-bind.txt')
    local renamed,why=os.rename(temporary,directory..'scene-bind.txt')
    if not renamed then return false,'bind publication failed: '..tostring(why) end
    local current,status_error=status(bind)
    local active=values[3]~=0 and values[4]~=0 and values[5]~=0
    if not current or (active and not current.ready)
        or (not active and (current.ready or current.reason~='idle')) then
        native_ready=false
        return false,status_error or current.reason
    end
    published=payload;native_ready=active and current.ready
    return true
end
local function reset()
    entries={};child_bindings={};published=nil;published_selection=nil;selection_refreshed_at=nil;selection_refresh_error=nil;stable_token=nil;stable_count=0
    if static_ready and initial and not stopped then
        local okay,problem=publish(nil,nil,nil)
        if not okay then report('waiting: '..tostring(problem)) end
    end
end
local function image_child(image,group,name)
    if not actual(image) or not valid(group) then return false end
    local okay,result=pcall(function()
        local full=image:GetFullName()
        return type(full)=='string' and full:match('[%.: ]([^%.: ]+)$')==name
            and address(image:GetClass())==address(slots[17])
            and address(slots[18](image))==address(group)
    end)
    return okay and result==true
end
local function visual_children(card,now)
    local pointer=address(card)
    local okay,group,lock=pcall(function() return card.LockGroup,card.img_Lock end)
    if not okay or not actual(group) then child_bindings[pointer]=nil;return 0,0 end
    local typed,is_panel=pcall(function() return address(group:GetClass())==address(functions.group_class) end)
    if not typed or not is_panel then child_bindings[pointer]=nil;return 0,0 end
    local group_address=address(group)
    local entry=child_bindings[pointer]
    if entry and entry.card==card and entry.group_address==group_address
        and now>=entry.time and now-entry.time<2
        and image_child(entry.lock,group,'img_Lock')
        and image_child(entry.mask,group,'NotOpen_1')
        and address(lock)==address(entry.lock) then
        return address(entry.lock),address(entry.mask)
    end
    -- Only enumerate this card's bounded panel. No global image scan or AS call.
    local found_lock,mask
    local scanned,count=pcall(function() return functions.child_count(group) end)
    if scanned and type(count)=='number' and count==math.floor(count) and count>=0 and count<=64 then
        for index=0,count-1 do
            local read,child=pcall(functions.child_at,group,index)
            if read then
                if image_child(child,group,'img_Lock') then
                    if found_lock then found_lock=false;break end
                    found_lock=child
                elseif image_child(child,group,'NotOpen_1') then
                    if mask then mask=false;break end
                    mask=child
                end
            end
        end
    end
    if found_lock and mask and address(found_lock)==address(lock) then
        child_bindings[pointer]={card=card,group_address=group_address,time=now,lock=found_lock,mask=mask}
        return address(found_lock),address(mask)
    end
    child_bindings[pointer]=nil
    -- Incomplete UI bindings must not disable the existing placement/selection.
    return 0,0
end
local function publish_selection(world)
    if not initial or not native_ready or not valid(world) then return false end
    local pointers,seen,cards={},{},{}
    local world_address=address(world)
    local widgets=objects('U_UI_SelectMoodPose')
    if not widgets then return false,'pose widget query unavailable' end
    for _,widget in pairs(widgets) do
        if actual(widget) and address(world_of(widget))==world_address then
            local pointer=address(widget)
            if pointer~=0 and not seen[pointer] then
                seen[pointer]=true;pointers[#pointers+1]=pointer;cards[pointer]=widget
                if #pointers>2048 then return false,'selection widget count exceeds native bound' end
            end
        end
    end
    for pointer in pairs(child_bindings) do if not seen[pointer] then child_bindings[pointer]=nil end end
    table.sort(pointers)
    local now=os.time()
    local payload=string.format('FD_SCENE_2 %s %s %d\n',initial.pid,initial.created,#pointers)
    for _,pointer in ipairs(pointers) do
        local lock,mask=visual_children(cards[pointer],now)
        payload=payload..string.format('%x %x %x\n',pointer,lock,mask)
    end
    if payload==published_selection and selection_refreshed_at
        and now>=selection_refreshed_at and now-selection_refreshed_at<2 then
        return selection_refresh_error==nil,selection_refresh_error
    end
    if payload~=published_selection then
        local temporary=directory..'scene-selection.pending'
        local stream,problem=io.open(temporary,'wb')
        if not stream then return false,'selection file unavailable: '..tostring(problem) end
        local wrote=stream:write(payload);local closed=stream:close()
        if not wrote or not closed then return false,'selection file incomplete' end
        os.remove(directory..'scene-selection.txt')
        local renamed,why=os.rename(temporary,directory..'scene-selection.txt')
        if not renamed then return false,'selection publication failed: '..tostring(why) end
        published_selection=payload
    end
    -- Rate limit attempts as well as successes. Re-observe an unchanged list
    -- without rewriting it so original UI refresh/pooling cannot retain a lock.
    selection_refreshed_at=now
    -- This zero-argument export performs class/ownership/scene checks itself.
    -- It produces no scene-status response and never invokes AS from Lua.
    local okay,reason=pcall(refresh)
    if not okay then
        selection_refresh_error='native selection refresh failed: '..tostring(reason)
        return false,selection_refresh_error
    end
    selection_refresh_error=nil
    if #pointers>0 and not selection_reported then
        selection_reported=true
        log(string.format('panel observer submitted %d current-world widgets; native ownership checks retained',#pointers))
    end
    return true
end
local function current_world()
    local selected
    for _,instance in pairs(objects('U_GlobalInstance') or {}) do
        if actual(instance) then
            local world=world_of(instance)
            if world then
                if selected and address(selected)~=address(world) then return nil end
                selected=world
            end
        end
    end
    return selected
end
local function observe()
    if stopped then return end
    local resolved,path=resolve()
    if not resolved then report('waiting for reflection: '..tostring(path));return end
    local world=current_world()
    local manager,camera,pawn
    if world then
        local world_address=address(world)
        for _,candidate in pairs(objects('A_ClientHPreviewManager') or {}) do
            if actual(candidate) and address(world_of(candidate))==world_address then
                if manager then manager=nil;break end -- ambiguous scene: retain original behavior
                manager=candidate
            end
        end
        if manager then
            -- These two engine functions have native Func pointers. The AS
            -- Tick/input UFunctions above are addresses for the helper only.
            local okay,p,c=pcall(function()
                return functions.pawn(functions.library,world,0),functions.camera(functions.library,world,0)
            end)
            if okay and actual(p) and actual(c) and address(world_of(p))==world_address
                and address(world_of(c))==world_address then pawn=p;camera=c
            else manager=nil end
        end
    end
    if manager then
        local token=table.concat({address(world),address(manager),address(camera),address(pawn)},':')
        if token~=stable_token then
            stable_token=token;stable_count=1;child_bindings={};published_selection=nil;selection_refreshed_at=nil;selection_refresh_error=nil
            local cleared,problem=publish(nil,nil,nil)
            if not cleared then report('waiting: '..tostring(problem));return end
            report('waiting for a stable local experiment preview scene');return
        end
        stable_count=stable_count+1
        if stable_count<2 then return end
        if not load_native() then return end
    else
        stable_token=nil;stable_count=0
        if not initial then report('idle: native helper deferred until an active local preview scene');return end
    end
    local okay,problem=publish(manager,camera,pawn)
    if not okay then report('waiting: '..tostring(problem));return end
    if native_ready and manager then
        local refreshed,why=publish_selection(world)
        if refreshed then report('native scene candidate bound; original placement hints retained')
        else report('native scene candidate bound; panel observation waiting: '..tostring(why)) end
    else report('idle: native experiment observer has no local preview binding') end
end
local pending=false
local function queue(callback)
    if pending or stopped then return end
    pending=true
    local queued,problem=pcall(ExecuteInGameThread,function()
        local okay,why=xpcall(callback,debug.traceback)
        pending=false
        if not okay then
            -- A failed observer cannot retain a previous scene's actor binding.
            reset();report('waiting: '..tostring(why))
        end
    end)
    if not queued then pending=false;report('waiting for game thread: '..tostring(problem)) end
end
if type(RegisterLoadMapPostHook)=='function' then
    local okay,problem=pcall(RegisterLoadMapPostHook,function() reset() end)
    if not okay then report('map lifecycle observer unavailable: '..tostring(problem)) end
end
local ticks=0
LoopAsync(1000,function()
    queue(function()
        ticks=ticks+1
        if initial and ticks%5==0 then
            local current,problem=status(probe)
            if not current or current.reason:find('^unsupported_') then
                reset();stopped=true;report('DISABLED: '..tostring(problem or current.reason));return
            end
            if not current.ready then published=nil;native_ready=false end
        end
        observe()
    end)
    return false
end)
log('v1.0 startup observer armed; native loading deferred; default enabled; no shortcuts')
