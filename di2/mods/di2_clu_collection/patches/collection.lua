-- The native PC menu rejects synthetic SKUs through Player_IsCharacterValid.
-- Adapt only the registered CLU route. No native catalog, save or lock writes.
if not VirtualReader or not VirtualReader.IsIGPValid or not VirtualReader.IsAvatarLocked then
 return false,'VirtualReader class methods unavailable'
end
if VirtualReader._CrabeCluCollectionPatch then return true,'adapter already installed' end
local function ownedClu(gateway)
 if gateway~='TRN_Clu' then return false,false end
 local data=VirtualReaderData
 local rows=data and data.SourceAvatarData
 if not rows then return false,false end
 local i=1
 while i<=#rows do
  local row=rows[i]
  if row.Gateway==gateway and row._CrabeModId=='local.di2.clu' and row.sku_id=='2000202' then
   local runtime=Crabe or (_G and _G.Crabe)
   local ready=runtime and runtime.Patches and runtime.Patches.ready
   return true,ready and ready('local.di2.clu')==true or false
  end
  i=i+1
 end
 return false,false
end
local valid=VirtualReader.IsIGPValid
local locked=VirtualReader.IsAvatarLocked
VirtualReader.IsIGPValid=function(self,gateway,...)
 local owned,ready=ownedClu(gateway)
 -- Browsing a registered entry must not depend on loading a Toy Box first.
 -- Selection is still protected by IsAvatarLocked below.
 if owned then return true end
 return valid(self,gateway,...)
end
VirtualReader.IsAvatarLocked=function(self,gateway,...)
 local owned,ready=ownedClu(gateway)
 if owned then return not ready end
 return locked(self,gateway,...)
end
local build=VirtualReader.BuildCharacterList
if build then
 VirtualReader.BuildCharacterList=function(self,...)
  local result=build(self,...)
  local owned,ready=ownedClu('TRN_Clu')
  local visible=false
  local options=self.MenuOptions or {}
  local i=1
  while i<=#options do if options[i]=='TRN_Clu' then visible=true end;i=i+1 end
  VirtualReader._CrabeCluMenuStatus='registered='..(owned and 'yes' or 'no')..' ready='..(ready and 'yes' or 'no')..' inMenu='..(visible and 'yes' or 'no')
  return result
 end
end
VirtualReader._CrabeCluCollectionPatch=true
return true,'scoped CLU native carousel validity/lock adapter installed'
