-- DI2 compatibility preview. Original CrabeMenu concept/categories: Lucas Lhomme.
-- Optional Lua mod: no automatic cheats or 3.0 addresses. Health hooks require an explicit request.
local status='Ready. Player/Sparks, roster switching and single-level progression are available for testing.'
local sparks,sku='not refreshed','not refreshed'
local level='not refreshed'
local characters,selected,filter={},nil,''
local function run(label,fn,...)
    local ok,value=pcall(fn,...)
    status=ok and label..': '..tostring(value or 'OK') or label..': '..tostring(value)
    return ok,value
end
local function unavailable(label,reason)
    ImGui.TextDisabled(label..' - '..reason)
end
local stealth=false
local stealthActor
local function updateStealth()
    local bridge=Crabe.ActorStates
    if not bridge then return end
    local actor=Game.GetAvatarHandle()
    if stealthActor and (not stealth or actor~=stealthActor) then
        if not bridge.set(stealthActor,'IgnoredByEnemies',false) then status='Could not release stealth state; retry Disable stealth';return false end
        stealthActor=nil
    end
    if stealth and actor then
        if not bridge.set(actor,'IgnoredByEnemies',true) then stealth=false;status='Could not apply stealth state';return false end
        stealthActor=actor
    end
end
local expansion
local chunk,loadError=loadfile('mods/crabemenu/categories.lua')
if chunk then
    local ok,factory=pcall(chunk)
    if ok and type(factory)=='function' then
        ok,expansion=pcall(factory,function(value) status=tostring(value) end)
        if not ok then status='Category module error: '..tostring(expansion);expansion=nil end
    else status='Category module failed: '..tostring(factory) end
else status='Category module unavailable: '..tostring(loadError) end
if expansion then Crabe.DI2Menu=expansion end
Crabe.Mod.register({
    name='CrabeMenu (DI2)',
    onInit=function() Crabe.write('[CrabeMenu DI2] Category expansion initialized');if expansion then run('Preferences',expansion.loadPrefs) end end,
    onUpdate=function() updateStealth();if expansion then expansion.update() end end,
    onDraw=function()
        if ImGui.Begin('CrabeMenu - Disney Infinity 2.0') then
            ImGui.Text('Compatibility preview | F5 shows/hides loader and mod windows')
            if ImGui.BeginTabBar('CrabeMenuCategories') then
                if ImGui.BeginTabItem('Player & Heroes') then
                    if ImGui.Button('Refresh player info') then
                        local ok,value=run('Sparks',Game.GetSparks);sparks=ok and tostring(value) or 'unavailable'
                        ok,value=run('Avatar SKU',Game.GetAvatarSku);sku=ok and tostring(value) or 'unavailable'
                        ok,value=run('Avatar level',Game.GetAvatarLevel);level=ok and tostring(value) or 'unavailable'
                    end
                    ImGui.Text('Sparks: '..sparks);ImGui.Text('Avatar SKU: '..sku)
                    ImGui.Text('Level: '..level)
                    if Game.Capabilities.addSparks then
                        if ImGui.Button('Add 100 Sparks') then run('Add Sparks',Game.AddSparks,100) end
                        ImGui.SameLine()
                        if ImGui.Button('Add 1000 Sparks') then run('Add Sparks',Game.AddSparks,1000) end
                    else unavailable('Add Sparks','native binding unavailable') end
                    if Game.Capabilities.levelUp then
                        if ImGui.Button('Level up current character (+1)') then run('Level up',Game.LevelUpAvatar) end
                    else unavailable('Level up','2.0 native binding unavailable') end
                    unavailable('Direct level setting / skill-point editing / respec','not yet ported')
                    ImGui.Separator()
                    if ImGui.Button('Refresh character roster') then
                        local ok,value=run('Roster',Game.ListCharacters)
                        if ok then characters=value;selected=nil;status='Loaded '..#characters..' roster entries' end
                    end
                    filter=ImGui.InputText('Filter characters',filter)
                    ImGui.BeginChild('Character roster',0,170,true)
                    for _,row in ipairs(characters) do
                        local label=row.name..' ['..row.sku..']'..(row.modId and ' (mod)' or '')
                        if filter=='' or label:lower():find(filter:lower(),1,true) then
                            if ImGui.Selectable(label,selected==row.sku) then selected=row.sku end
                        end
                    end
                    ImGui.EndChild()
                    if selected and Game.Capabilities.characterSwitch then
                        if ImGui.Button('Switch to selected character') then run('Character swap',Game.SetCharacter,selected) end
                    end
                    ImGui.TextDisabled('Switching and level-up are experimental until verified in 2.0 gameplay.')
                    ImGui.EndTabItem()
                end
                if ImGui.BeginTabItem('Cheats') then
                    local cheats=Crabe.Cheats
                    if cheats then
                        ImGui.Text('Experimental health cheats - uses the dominant HUD health component')
                        if ImGui.Button('Track player health') then run('Track health',cheats.track) end
                        ImGui.Text(cheats.status())
                        ImGui.Text('God Mode: '..(cheats.isGodMode() and 'ON' or 'OFF'))
                        if ImGui.Button('Enable God Mode') then
                            local ok,value=run('God Mode',cheats.setGodMode,true)
                            if ok and not value then status='Player health not identified yet. Track health, wait with HUD visible, then retry.' end
                        end
                        ImGui.SameLine()
                        if ImGui.Button('Disable God Mode') then run('God Mode',cheats.setGodMode,false) end
                        if ImGui.Button('Refill health') then
                            local ok,value=run('Refill health',cheats.refillHealth)
                            if ok and not value then status='No valid HUD health target. Track health first.' end
                        end
                        if cheats.setOneShot then
                            ImGui.Separator()
                            ImGui.Text('One-shot kill: '..(cheats.isOneShot() and 'ON' or 'OFF'))
                            if ImGui.Button('Enable one-shot kills') then
                                local ok,value=run('One-shot kill',cheats.setOneShot,true)
                                if ok and not value then status='Track player health before enabling one-shot kills.' end
                            end
                            ImGui.SameLine()
                            if ImGui.Button('Disable one-shot kills') then run('One-shot kill',cheats.setOneShot,false) end
                            ImGui.TextDisabled('Damaging hits affect non-hero health targets, including allies/objects; not enemy-only.')
                        end
                        if ImGui.Button('Clear target and disable health cheats') then run('Clear health target',cheats.clearTarget) end
                        ImGui.TextDisabled('Verify the displayed health belongs to your hero. Cleared on mod character swaps and Lua-state transitions.')
                    else unavailable('Health cheats','requires loader v0.17') end
                    local states=Crabe.ActorStates
                    if states and states.supported('IgnoredByEnemies') then
                        ImGui.Separator()
                        ImGui.Text('Stealth: '..(stealth and 'ON' or 'OFF'))
                        if ImGui.Button('Enable stealth') then
                            local ok=run('Stealth',function()
                                assert(Game.HasActiveAvatar(),'Load a Toy Box with an active player first')
                                stealth=true;assert(updateStealth()~=false,'Actor-state write failed');return 'Enabled (test enemy detection)'
                            end)
                            if not ok then stealth=false end
                        end
                        ImGui.SameLine()
                        if ImGui.Button('Disable stealth') then
                            stealth=false;run('Stealth',updateStealth)
                        end
                        ImGui.TextDisabled('Uses 2.0 IgnoredByEnemies targeting exclusion. Test detection with enemies.')
                    else unavailable('Stealth','actor-state bridge unavailable') end
                    unavailable('Full hit-knockdown immunity','research in progress')
                    unavailable('Game speed / editor bypass','not ported')
                    ImGui.EndTabItem()
                end
                if expansion then expansion.drawTabs() else unavailable('Additional categories',status) end
                if ImGui.BeginTabItem('Mods') then
                    for _,mod in ipairs(Crabe.Mod.list()) do ImGui.Text(mod.name..' ['..mod.id..']') end
                    ImGui.EndTabItem()
                end
                if ImGui.BeginTabItem('Settings') then
                    ImGui.Text('F5: toggle overlay | F6: menu/game mouse');ImGui.Text('Console: enter Lua, e.g. return 2+2')
                    if expansion then expansion.drawSettings() end
                    ImGui.EndTabItem()
                end
                ImGui.EndTabBar()
            end
            ImGui.Separator();ImGui.Text(status)
        end
        ImGui.End()
    end
})
