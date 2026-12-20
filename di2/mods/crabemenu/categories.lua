-- DI2 menu expansion. Calls are traced in this package's research notes.
-- No DI3 addresses, autoplay, inventory unlocks or automatic engine writes.
return function(report)
    local M={prefs={spawnFilter='',animationFilter='ava_'},inventory={},animations={},video={},world='not refreshed'}
    local preferencePath='mods/crabemenu/settings.ini'
    local videoKeys={'Bloom','SSAO','FXAA','MotionBlur','DepthOfField'}
    local videoLabels={Bloom='Bloom',SSAO='Ambient occlusion',FXAA='Anti-aliasing',MotionBlur='Motion blur',DepthOfField='Depth of field'}
    local timer={running=false,elapsed=0,splits={}}
    M.timer=timer
    local loadedCatalog=false
    local chosenAnimation,chosenItem,lastLeave
    local inventoryPlayer,inventoryWorld,pendingSpawn
    local lastBatch,pendingUndo
    local function native(name)
        assert(type(_G[name])=='function',name..' is not available in this Lua state')
        return _G[name]
    end
    local function active()
        assert(Game and type(Game.HasActiveAvatar)=='function' and Game.HasActiveAvatar(),'Load a Toy Box with an active character first')
    end
    local function player() return native('Players_GetHostPlayerID')() end
    local function clock()
        local value=native('System_TimerSecPausable')()
        assert(type(value)=='number' and value==value and value~=math.huge and value~=-math.huge,'Game clock is unavailable')
        return value
    end
    local function currentWorld() return tostring(native('UI_CurrentWorldName')()) end
    local function execute(label,fn,...)
        local ok,value=pcall(fn,...)
        report(label..': '..(ok and tostring(value or 'OK') or tostring(value)))
        return ok,value
    end
    local function enabled(name) return type(_G[name])=='function' end
    local function encode(s) return (s:gsub('[^%w _%-]',function(c) return string.format('%%%02X',string.byte(c)) end)) end
    local function decode(s) return (s:gsub('%%(%x%x)',function(x) return string.char(tonumber(x,16)) end)) end
    function M.loadPrefs()
        if not io or type(io.open)~='function' then return 'File access is unavailable' end
        local f=io.open(preferencePath,'r');if not f then return 'Using default filters' end
        -- Data only: never loadfile/dofile user preferences.
        local body=f:read(4097) or '';f:close()
        assert(#body<=4096,'Preferences exceed 4 KiB')
        for key,value in body:gmatch('([%a]+)=([^\r\n]*)') do
            if M.prefs[key]~=nil then
                value=decode(value)
                if #value<=128 and not value:find('[%z\r\n]') then M.prefs[key]=value end
            end
        end
        return 'Menu filters loaded'
    end
    function M.savePrefs()
        assert(io and type(io.open)=='function','File access is unavailable')
        for _,key in ipairs({'spawnFilter','animationFilter'}) do assert(#M.prefs[key]<=128,'Filter is too long') end
        local f,err=io.open(preferencePath,'w');assert(f,err)
        local ok,writeError=f:write('spawnFilter='..encode(M.prefs.spawnFilter)..'\nanimationFilter='..encode(M.prefs.animationFilter)..'\n')
        local closed,closeError=f:close();assert(ok,writeError);assert(closed,closeError)
        return 'Menu filters saved'
    end
    function M.refreshInventory()
        active()
        local owner,world=player(),currentWorld()
        local types,categories,recipes={},{},{}
        -- inventorysourcegrid.lua root/12: 11 arguments; output tables 7..9.
        native('Place_GetInvItems')(false,native('UI_GetInventoryFilter')(),owner,nil,nil,nil,types,categories,recipes,false,'MCAT_Classic')
        local rows,seen={},{}
        for category,bucket in pairs(types) do
            if type(bucket)=='table' then for _,row in pairs(bucket) do
                local name=type(row)=='table' and row.invItemName
                if type(name)=='string' and name~='' and not seen[name] then
                    seen[name]=true;rows[#rows+1]={name=name,category=tostring(category),rro=tostring(row.rroObjectName or '')}
                end
            end end
        end
        table.sort(rows,function(a,b) return a.name<b.name end);M.inventory=rows;chosenItem=nil
        inventoryPlayer,inventoryWorld=owner,world
        return tostring(#rows)..' native inventory items'
    end
    local function finite(value)
        return type(value)=='number' and value==value and math.abs(value)<math.huge
    end
    local function batchContext(batch)
        return Game.HasActiveAvatar() and player()==batch.player and
            currentWorld()==batch.world and Game.GetAvatarHandle()==batch.avatar
    end
    -- presentation/catalog.lua root/49, PC branch. Resolve the player-specific RRO.
    local function spawn(request)
        active()
        assert(player()==request.player and currentWorld()==request.world,'Player or world changed; refresh placeable items')
        local owner=request.player
        local details=native('UI_GetItemDetailsForPlayer')
        local start=native('Place_StartPlaceMode')
        local calculate=native('Place_CalculateSpawnPosition')
        local create=native(request.x and 'Place_CreateGhostAtLocation' or 'Place_CreateGhost')
        local place=native('Place_PlaceObject')
        local stop=native('Place_StopPlaceMode')
        local increment=native('Place_IncrementObjectsUsedCount')
        local rro=details('Inventory',owner,request.name,'rrofile')
        assert(type(rro)=='string' and rro~='' and rro~='none','The selected item has no placeable RRO')
        local tracking=Crabe and Crabe.SpawnTracking
        local avatar=tracking and Game.GetAvatarHandle()
        local batch={name=request.name,player=owner,world=request.world,avatar=avatar,objects={}}
        local tracked={}

        local requested=0
        for _=1,request.count do
            local ghost=0
            local ok,err=pcall(function()
                start(owner)
                calculate(owner)
                if request.x then ghost=create(owner,0,rro,request.x,request.y,request.z)
                else ghost=create(owner,0,rro) end
                assert(ghost and ghost~=0,'The game did not create a placement ghost')
                local handle,identity
                if tracking then
                    local placed
                    placed,handle,identity=tracking.place(owner,ghost)
                    assert(placed,handle)
                else
                    place(owner,ghost)
                end
                requested=requested+1
                if handle and identity and avatar and not tracked[handle] then
                    tracked[handle]=true
                    batch.objects[#batch.objects+1]={handle=handle,identity=identity}
                end
                lastBatch=#batch.objects>0 and batch or nil
            end)
            local stopped,stopError=pcall(stop,owner,ok and 0 or (ghost or 0),not ok)
            if ok then
                local counted,countError=pcall(increment,request.name,1)
                if not counted then error('Placement requested, but usage update failed: '..tostring(countError)) end
            end
            if not stopped then error('Placement cleanup failed after '..requested..' request(s): '..tostring(stopError)) end
            if not ok then error('Stopped after '..requested..' request(s): '..tostring(err)) end
        end
        local summary='Requested '..requested..' placement(s) for '..request.name
        if tracking then summary=summary..'; '..#batch.objects..' tracked for undo' end
        return summary
    end
    function M.queueSpawn(name,count,x,y,z)
        active()
        assert(not pendingSpawn and not pendingUndo,'A placement or undo is already queued')
        assert(player()==inventoryPlayer and currentWorld()==inventoryWorld,'Refresh placeable items for this player and world')
        local found=false
        for _,row in ipairs(M.inventory) do if row.name==name then found=true;break end end
        assert(found,'Select an item from the refreshed inventory')
        count=count or 1
        assert(finite(count) and count%1==0 and count>=1 and count<=10,'Count must be an integer from 1 to 10')
        if x~=nil or y~=nil or z~=nil then
            assert(finite(x) and finite(y) and finite(z),'X, Y and Z must be finite numbers')
        end
        pendingSpawn={name=name,count=count,player=inventoryPlayer,world=inventoryWorld,x=x,y=y,z=z}
        return 'Queued '..name
    end
    function M.queueUndo()
        assert(not pendingSpawn and not pendingUndo,'A placement or undo is already queued')
        assert(lastBatch and batchContext(lastBatch),'No tracked spawn batch for this character and world')
        pendingUndo=lastBatch
        return 'Queued undo for '..lastBatch.name
    end
    local function undo(batch)
        assert(lastBatch==batch and batchContext(batch),'The last spawn batch is no longer active')
        local delete=native('Place_DeletePickedObject')
        local tracking=assert(Crabe and Crabe.SpawnTracking,'Spawn tracking is unavailable')
        local requested,skipped,failed=0,0,0
        -- Consume once. Never resend a handle after an ambiguous native result.
        lastBatch=nil
        for i=#batch.objects,1,-1 do
            local object=batch.objects[i]
            if tracking.matches(object.handle,object.identity) then
                if pcall(delete,batch.player,object.handle) then requested=requested+1
                else failed=failed+1 end
            else
                skipped=skipped+1
            end
        end
        return string.format('%d deletion request(s), %d missing or changed, %d failed',requested,skipped,failed)
    end
    function M.openPlacement()
        active()
        -- Measured DI2 UI_TriggerToyTree wrapper reads only integer player arg 1.
        local accepted=native('UI_TriggerToyTree')(player())
        assert(accepted~=false and accepted~=0,'The game declined to open the Toy Tree menu')
        return 'Toy Tree menu requested. Press F5 to return input to the game.'
    end
    function M.loadAnimations()
        if loadedCatalog then return #M.animations..' DI2 choreographies' end
        local chunk,err=loadfile('mods/crabemenu/choreographies.lua');assert(chunk,err)
        local raw=chunk();assert(type(raw)=='string','Invalid choreography catalog')
        local list,seen={},{}
        for name in raw:gmatch('[^\r\n]+') do
            assert(name:match('^[a-z0-9_%-]+$'),'Invalid choreography name')
            if not seen[name] then list[#list+1]=name;seen[name]=true end
        end
        table.sort(list);M.animations=list;M.animationNames=seen;loadedCatalog=true
        return #list..' DI2 choreographies'
    end
    function M.playAnimation(name)
        active();M.loadAnimations()
        assert(M.animationNames[name],'Select a shipped DI2 choreography first')
        -- economy_alert.lua root/2: PlayAwardCho(playerNum, awardCho).
        native('PlayAwardCho')(player(),name)
        return 'Requested '..name
    end
    function M.refreshWorld()
        M.world=currentWorld()
        local values={}
        for _,key in ipairs(videoKeys) do
            if enabled('Settings_Get'..key..'Enabled') and enabled('Settings_Set'..key..'Enabled') then
                local value=_G['Settings_Get'..key..'Enabled']()
                assert(type(value)=='boolean' or value==0 or value==1,'Invalid video setting: '..key)
                values[key]=value==true or value==1
            end
        end
        M.video=values
        return M.world
    end
    function M.applyVideo()
        assert(next(M.video)~=nil,'Read current video settings first')
        -- settingsvideo.lua setter closures accept one value; Apply takes none.
        for _,key in ipairs(videoKeys) do
            if M.video[key]~=nil then native('Settings_Set'..key..'Enabled')(M.video[key]) end
        end
        native('Settings_ApplyVideoSettings')()
        return 'Video changes applied'
    end
    function M.returnToHub()
        active();local now,world=clock(),currentWorld()
        assert(not lastLeave or world~=lastLeave.world or now-lastLeave.time>=5,'A hub transition was already requested')
        lastLeave={time=now,world=world}
        -- pausemenu.lua root/11/4: one player number, no invented level ID.
        native('UI_ReturnToHub')(player())
        return 'Hub transition requested'
    end
    function M.update()
        if lastBatch then
            local ok,sameContext=pcall(batchContext,lastBatch)
            if not ok or not sameContext then lastBatch=nil end
        end
        if pendingUndo then
            local batch=pendingUndo
            pendingUndo=nil
            execute('Undo spawn batch',undo,batch)
        end
        if pendingSpawn then
            local request=pendingSpawn
            pendingSpawn=nil
            execute('Spawn',spawn,request)
        end
        if not timer.running then return end
        local ok,now=pcall(clock)
        local worldOk,world=pcall(currentWorld)
        if not ok or not worldOk or now<timer.last or world~=timer.world then
            timer.running=false;report('Practice timer paused: world or game clock changed');return
        end
        timer.elapsed=timer.elapsed+(now-timer.last);timer.last=now
    end
    function M.startTimer()
        active();if timer.running then return 'Already running' end
        timer.last=clock();timer.world=currentWorld();timer.running=true;return 'Practice timer started'
    end
    function M.pauseTimer() M.update();timer.running=false;return 'Practice timer paused' end
    function M.resetTimer() timer.running=false;timer.elapsed=0;timer.splits={};return 'Practice timer reset' end
    function M.splitTimer()
        M.update();assert(timer.running,'Start the practice timer first');assert(#timer.splits<1000,'Split limit reached')
        timer.splits[#timer.splits+1]=timer.elapsed;return string.format('Split %d: %.3f s',#timer.splits,timer.elapsed)
    end
    local function contains(value,filter) return filter=='' or value:lower():find(filter:lower(),1,true)~=nil end
    local function action(label,fn) if ImGui.Button(label) then execute(label,fn) end end
    local spawnCount='1'
    local useCoordinates=false
    local spawnX,spawnY,spawnZ='0','0','0'
    function M.drawTabs()
        if ImGui.BeginTabItem('Spawners') then
            ImGui.Text('Toy Box inventory and native placement')
            action('Refresh placeable items',M.refreshInventory)
            if enabled('UI_TriggerToyTree') then action('Open Toy Tree menu',M.openPlacement) end
            M.prefs.spawnFilter=ImGui.InputText('Filter items',M.prefs.spawnFilter)
            local shown,total=0,0
            ImGui.BeginChild('DI2InventoryItems',0,200,true)
            for _,row in ipairs(M.inventory) do if contains(row.name,M.prefs.spawnFilter) then
                total=total+1
                if shown<200 then
                    shown=shown+1
                    if ImGui.Selectable(row.name,chosenItem==row) then chosenItem=row end
                end
            end end
            ImGui.EndChild();ImGui.Text(string.format('%d matching items (showing up to 200)',total))
            if chosenItem then
                ImGui.Text(chosenItem.category);ImGui.Text(chosenItem.rro)
                spawnCount=ImGui.InputText('Count (1-10)',spawnCount)
                useCoordinates=ImGui.Checkbox('Use world coordinates',useCoordinates)
                if useCoordinates then
                    spawnX=ImGui.InputText('X',spawnX)
                    spawnY=ImGui.InputText('Y',spawnY)
                    spawnZ=ImGui.InputText('Z',spawnZ)
                end
                action('Spawn selected item',function()
                    local count=assert(tonumber(spawnCount),'Enter a numeric count')
                    if useCoordinates then
                        return M.queueSpawn(chosenItem.name,count,tonumber(spawnX) or false,tonumber(spawnY) or false,tonumber(spawnZ) or false)
                    end
                    return M.queueSpawn(chosenItem.name,count)
                end)
            end
            ImGui.TextDisabled('Use a Toy Box with the in-game editor closed. Placement depends on the item and world.')
            if lastBatch then
                ImGui.Text(string.format('Last tracked batch: %s (%d objects)',lastBatch.name,#lastBatch.objects))
                action('Undo Last Spawn Batch',M.queueUndo)
            end
            ImGui.EndTabItem()
        end
        if ImGui.BeginTabItem('Animations') then
            action('Load DI2 animation catalog',M.loadAnimations)
            M.prefs.animationFilter=ImGui.InputText('Filter animations',M.prefs.animationFilter)
            ImGui.BeginChild('DI2Animations',0,200,true)
            local shown=0
            for _,name in ipairs(M.animations) do if shown<200 and contains(name,M.prefs.animationFilter) then
                shown=shown+1;if ImGui.Selectable(name,chosenAnimation==name) then chosenAnimation=name end
            end end
            ImGui.EndChild();ImGui.Text(tostring(#M.animations)..' catalog names (showing up to 200 matches)')
            if chosenAnimation then
                ImGui.Text(chosenAnimation)
                if enabled('PlayAwardCho') then action('Play selected animation',function() return M.playAnimation(chosenAnimation) end)
                else ImGui.TextDisabled('Playback binding is unavailable in this Lua state.') end
            end
            ImGui.TextDisabled('Use an animation suited to the current character. Playback is one request per click.')
            ImGui.EndTabItem()
        end
        if ImGui.BeginTabItem('World') then
            action('Read world and video settings',M.refreshWorld);ImGui.Text('World: '..M.world)
            for _,key in ipairs(videoKeys) do if M.video[key]~=nil then M.video[key]=ImGui.Checkbox(videoLabels[key],M.video[key]) end end
            if next(M.video) then action('Apply video changes',M.applyVideo) end
            if enabled('UI_ReturnToHub') then action('Return to hub',M.returnToHub) end
            ImGui.TextDisabled('Free camera, sky changes and arbitrary world loading still need DI2 engine mappings.')
            ImGui.EndTabItem()
        end
        if ImGui.BeginTabItem('Speedrun') then
            ImGui.Text(string.format('Practice time: %.3f s (%s)',timer.elapsed,timer.running and 'running' or 'paused'))
            if enabled('System_TimerSecPausable') then
                action('Start / resume practice timer',M.startTimer);ImGui.SameLine();action('Pause practice timer',M.pauseTimer)
                action('Record split',M.splitTimer);ImGui.SameLine();action('Reset practice timer',M.resetTimer)
            else ImGui.TextDisabled('The DI2 game clock is unavailable in this Lua state.') end
            ImGui.BeginChild('DI2TimerSplits',0,130,true)
            for index,value in ipairs(timer.splits) do ImGui.Text(string.format('%d: %.3f s',index,value)) end
            ImGui.EndChild()
            ImGui.TextDisabled('Uses the pausable game clock; pauses on world changes. Manual splits; no speed patches.')
            ImGui.EndTabItem()
        end
    end
    function M.drawSettings()
        action('Save menu preferences',M.savePrefs);ImGui.SameLine();action('Reload menu preferences',M.loadPrefs)
        action('Reset menu filters',function() M.prefs.spawnFilter='';M.prefs.animationFilter='ava_';return 'Filters reset (not saved)' end)
        ImGui.TextDisabled('Saves filters only. Cheats, playback and timers never start from saved settings.')
        ImGui.TextDisabled('Loader key remapping is not implemented; F5/F6/F10 retain their current bindings.')
    end
    return M
end
