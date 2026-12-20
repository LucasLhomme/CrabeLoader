from pathlib import Path
import subprocess,hashlib,json,shutil,datetime,os,zipfile,pefile
root=Path(__file__).resolve().parent
game=Path(r'F:\Games\Disney Infinity - Gold Collection\Disney Infinity 2.0')
running=subprocess.check_output(['tasklist','/FI','IMAGENAME eq DisneyInfinity2.exe','/FO','CSV','/NH'],text=True)
if 'disneyinfinity2.exe' in running.lower():raise SystemExit('GAME_RUNNING: close 2.0 before installing the optional CrabeMenu preview.')
report=json.loads((root/'installation.json').read_text())
target=game/'CrabeLoader.asi';mod=game/'mods/crabemenu';example=game/'mods/di2_example/mod.json'
if mod.exists() or example.exists():raise SystemExit('Existing mod or example manifest preserved; refusing overwrite')
if hashlib.sha256(target.read_bytes()).hexdigest()!=report['installed']['CrabeLoader.asi']:raise SystemExit('Installed ASI changed; refusing overwrite')
src=root/'build/Release/CrabeLoader.asi';pe=pefile.PE(str(src))
if pe.FILE_HEADER.Machine!=0x14c or b'CrabeLoaderBootstrap' not in {s.name for s in pe.DIRECTORY_ENTRY_EXPORT.symbols}:raise SystemExit('Invalid ASI')
backup=root/'Backups'/datetime.datetime.now().strftime('%Y%m%d-%H%M%S');backup.mkdir(parents=True)
shutil.copy2(target,backup/target.name)
tmp=game/'CrabeLoader.asi.update-temp';shutil.copy2(src,tmp)
if hashlib.sha256(src.read_bytes()).digest()!=hashlib.sha256(tmp.read_bytes()).digest():raise SystemExit('Staged ASI verification failed')
swapped=False
try:
 shutil.copytree(root/'CrabeMenu2',mod)
 for p in (root/'CrabeMenu2').rglob('*'):
  if p.is_file() and hashlib.sha256(p.read_bytes()).digest()!=hashlib.sha256((mod/p.relative_to(root/'CrabeMenu2')).read_bytes()).digest():raise RuntimeError('Mod copy mismatch')
 example.write_text(json.dumps({'manifestVersion':1,'id':'local.di2.example','name':'DI2 UI example','version':'0.1.0','games':['di2'],'enabled':False,'entry':'main.lua'},indent=2))
 os.replace(tmp,target);swapped=True
except BaseException:
 if swapped:shutil.copy2(backup/'CrabeLoader.asi',target)
 if mod.exists():shutil.move(str(mod),str(backup/'partial-crabemenu'))
 if example.exists():example.unlink()
 raise
with zipfile.ZipFile(root/'CrabeMenu-DI2-preview.zip','w',zipfile.ZIP_DEFLATED) as z:
 for p in (root/'CrabeMenu2').rglob('*'):
  if p.is_file():z.write(p,('crabemenu/'+p.relative_to(root/'CrabeMenu2').as_posix()))
report['installed']['CrabeLoader.asi']=hashlib.sha256(target.read_bytes()).hexdigest()
report['current_version']='0.13'
report['optional_crabemenu']={'path':str(mod),'backup':str(backup),'example_enabled':False,'gameplay_tested':False,'full_menu_port':False}
(root/'installation.json').write_text(json.dumps(report,indent=2))
print('Installed loader v0.13 + optional mods/crabemenu. UI example retained but disabled by manifest. Backup:',backup)
