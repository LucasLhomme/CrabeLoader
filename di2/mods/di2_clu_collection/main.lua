Crabe.write('[CLU DI2 Collection] Native carousel adapter armed. Registered CLU is visible for browsing; selection waits for actor/dependency readiness.')
local previous
Crabe.Mod.register({name='CLU collection diagnostics',onUpdate=function()
 local data=VirtualReaderData
 local rows=data and data.SourceAvatarData or {}
 local owned=false
 local i=1
 while i<=#rows do
  local row=rows[i]
  if row.Gateway=='TRN_Clu' and row._CrabeModId=='local.di2.clu' then owned=true end
  i=i+1
 end
 local status='sourceRows='..#rows..' registered='..(owned and 'yes' or 'no')..' ready='..(Crabe.Patches.ready('local.di2.clu') and 'yes' or 'no')..' nativeMenu='..(VirtualReader and VirtualReader._CrabeCluMenuStatus or 'not-built')
 if status~=previous then previous=status;Crabe.write('[CLU DI2 Collection] '..status)end
end})
