from pathlib import Path
import subprocess,json,hashlib,shutil,datetime,os,pefile
root=Path(__file__).resolve().parent
game=Path(r'F:\Games\Disney Infinity - Gold Collection\Disney Infinity 2.0')
running=subprocess.check_output(['tasklist','/FI','IMAGENAME eq DisneyInfinity2.exe','/FO','CSV','/NH'],text=True)
if 'disneyinfinity2.exe' in running.lower():raise SystemExit('GAME_RUNNING: close 2.0 before updating the ASI.')
report=json.loads((root/'installation.json').read_text());target=game/'CrabeLoader.asi';src=root/'build/Release/CrabeLoader.asi'
if hashlib.sha256(target.read_bytes()).hexdigest()!=report['installed']['CrabeLoader.asi']:raise SystemExit('Installed ASI changed; refusing overwrite')
pe=pefile.PE(str(src))
if pe.FILE_HEADER.Machine!=0x14c or b'CrabeLoaderBootstrap' not in {s.name for s in pe.DIRECTORY_ENTRY_EXPORT.symbols}:raise SystemExit('Invalid ASI')
backup=root/'Backups'/datetime.datetime.now().strftime('%Y%m%d-%H%M%S');backup.mkdir(parents=True)
shutil.copy2(target,backup/target.name)
tmp=game/'CrabeLoader.asi.update-temp'
shutil.copy2(src,tmp)
if hashlib.sha256(src.read_bytes()).digest()!=hashlib.sha256(tmp.read_bytes()).digest():raise SystemExit('Copy verification failed')
os.replace(tmp,target)
report['installed']['CrabeLoader.asi']=hashlib.sha256(target.read_bytes()).hexdigest()
report['intro_skip']={'dispatch_rva':'0xc8ddfc','cleanup_rva':'0xc8de62','original':'33f68bff','patched':'eb649090','gameplay_tested':False,'backup':str(backup)}
(root/'installation.json').write_text(json.dumps(report,indent=2))
report['current_version']='0.16'
report['screenshots']={'hotkey':'F10','format':'PNG','folder':str(game/'screenshots'),'gameplay_tested':False}
(root/'installation.json').write_text(json.dumps(report,indent=2))
print('Installed v0.16 F10 PNG screenshots; previous ASI backed up:',backup)
