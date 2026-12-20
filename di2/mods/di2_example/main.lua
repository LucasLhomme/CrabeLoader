-- Prototype lifecycle demonstration; no gameplay changes.
if Crabe and Crabe.Mod and Crabe.Mod.register and ImGui then
    local clicks,slider=0,1
    Crabe.Mod.register({
        name='DI2 Lua UI example',
        onDraw=function()
            if ImGui.Begin('DI2 Lua UI example') then
                ImGui.Text('Recorded on the script thread; rendered through D3D9.')
                ImGui.Text('Button clicks: '..clicks)
                if ImGui.Button('Count a click') then clicks=clicks+1 end
                slider=ImGui.SliderFloat('Demo value',slider,0,10)
                ImGui.Text('Demo value: '..slider)
            end
            ImGui.End()
        end
    })
    return 'DI2 example onDraw registered'
end
return 'DI2 example waiting for gameplay UI bindings'
