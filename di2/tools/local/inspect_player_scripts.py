from pathlib import Path
import sys,json,zipfile
sys.path.insert(0,r'F:\DisneyInfinityPortalTest\CarsHiddenAvatars\python_deps')
sys.path.insert(0,r'F:\DisneyInfinityPortalTest\CharacterRestorationResearch\Alice')
from research_pk_reader import Archive
from compare_config import Chunk
root=Path(__file__).resolve().parent/'PlayerResearch';root.mkdir(exist_ok=True)
game=Path(r'F:\Games\Disney Infinity - Gold Collection\Disney Infinity 2.0\assets')
report=[]
for rel in ['presentation/presentation.zip','presentation/virtualreader/virtualreader.zip','startup.zip','startup2.zip','startup3.zip','gamedb/gamedb.zip','gamedb/core/core.zip','scripts/scripts.zip','flash/flash.zip','flash/virtualreader/virtualreader.zip','meridianluanodes/meridianluanodes.zip']:
 p=game/rel
 if not p.exists():continue
 try:
  if zipfile.is_zipfile(p):
   class Zip:
    def __init__(self,p):self.file=zipfile.ZipFile(p);self.index={n.lower():n for n in self.file.namelist()}
    def extract(self,n):return self.file.read(self.index[n])
    def close(self):self.file.close()
   a=Zip(p)
  else:a=Archive(p)
 except Exception as e:report.append({'archive':rel,'error':str(e)});continue
 print(rel,'entries',len(a.index),'relevant',[n for n in a.index if any(k in n.lower() for k in ['virtual','skilltree','loadout'])][:15])
 for name in a.index:
  if not name.endswith('.lua'):continue
  raw=a.extract(name)
  if not (any(k in name.lower() for k in ['virtualreader','skilltree','characterselect','loadout']) or any(k in raw for k in [b'Players_ChangeAvatar',b'Players_AvatarLevelUp',b'Players_SetAvatarProgression'])):continue
  out=root/(rel.replace('/','_')+'__'+name.replace('/','_'));out.write_bytes(raw)
  try:chunk=Chunk(raw).read()
  except Exception as e:report.append({'archive':rel,'name':name,'error':str(e)});continue
  (out.with_suffix('.json')).write_text(json.dumps(chunk,indent=2))
  report.append({'archive':rel,'name':name,'file':str(out)})
 a.close()
(root/'index.json').write_text(json.dumps(report,indent=2))
print(json.dumps(report,indent=2)[:9000])
