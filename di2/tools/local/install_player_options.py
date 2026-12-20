from pathlib import Path
import subprocess,hashlib,json,shutil,datetime,os,zipfile
root=Path(__file__).resolve().parent
game=Path(r'F:\Games\Disney Infinity - Gold Collection\Disney Infinity 2.0')
running=subprocess.check_output(['tasklist','/FI','IMAGENAME eq DisneyInfinity2.exe','/FO','CSV','/NH'],text=True)
if 'disneyinfinity2.exe' in running.lower():raise SystemExit('GAME_RUNNING: close 2.0 before installing player options.')
report=json.loads((root/'installation.json').read_text());asi=game/'CrabeLoader.asi';mod=game/'mods/crabemenu'
if hashlib.sha256(asi.read_bytes()).hexdigest()!=report['installed']['CrabeLoader.asi']:raise SystemExit('Installed ASI changed; refusing overwrite')
with zipfile.ZipFile(root/'CrabeMenu-DI2-preview.zip') as old:
 for rel in ['main.lua','mod.json','README.md']:
  if (mod/rel).read_bytes()!=old.read('crabemenu/'+rel):raise SystemExit('CrabeMenu was edited; preserving '+rel)
backup=root/'Backups'/datetime.datetime.now().strftime('%Y%m%d-%H%M%S');(backup/'crabemenu').mkdir(parents=True)
shutil.copy2(asi,backup/asi.name)
shutil.copy2(root/'CrabeMenu-DI2-preview.zip',backup/'CrabeMenu-DI2-preview.zip')
for rel in ['main.lua','mod.json','README.md']:shutil.copy2(mod/rel,backup/'crabemenu'/rel)
files=[(asi,root/'build/Release/CrabeLoader.asi',backup/asi.name)]
files += [(mod/rel,root/'CrabeMenu2'/rel,backup/'crabemenu'/rel) for rel in ['main.lua','mod.json','README.md']]
changed=[]
try:
 for target,source,original in files:
  temp=target.with_name(target.name+'.update-temp');shutil.copy2(source,temp)
  if hashlib.sha256(source.read_bytes()).digest()!=hashlib.sha256(temp.read_bytes()).digest():raise RuntimeError('Copy mismatch')
  os.replace(temp,target);changed.append((target,original))
except BaseException:
 for target,original in reversed(changed):shutil.copy2(original,target)
 raise
with zipfile.ZipFile(root/'CrabeMenu-DI2-preview.zip','w',zipfile.ZIP_DEFLATED) as z:
 for p in (root/'CrabeMenu2').rglob('*'):
  if p.is_file():z.write(p,'crabemenu/'+p.relative_to(root/'CrabeMenu2').as_posix())
report['installed']['CrabeLoader.asi']=hashlib.sha256(asi.read_bytes()).hexdigest();report['current_version']='0.19'
report['health_cheats']={'mod_version':'0.4.0-preview.1','backup':str(backup),'gameplay_tested':False,'automatic_enable':False,'explicit_enable_disable':True,'one_shot':True}
report['mouse_mode']={'hotkey':'F6','keeps_overlay_visible':True,'suppresses_directinput':False,'gameplay_tested':False}
(root/'installation.json').write_text(json.dumps(report,indent=2))
print('Installed v0.19 guarded one-shot damage + optional CrabeMenu controls. Backup:',backup)
