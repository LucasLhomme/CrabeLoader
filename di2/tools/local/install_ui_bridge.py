from pathlib import Path
import subprocess,json,hashlib,shutil,datetime,os,pefile
root=Path(__file__).resolve().parent
game=Path(r'F:\Games\Disney Infinity - Gold Collection\Disney Infinity 2.0')
running=subprocess.check_output(['tasklist','/FI','IMAGENAME eq DisneyInfinity2.exe','/FO','CSV','/NH'],text=True)
if 'disneyinfinity2.exe' in running.lower():raise SystemExit('GAME_RUNNING: close 2.0 before installing queued console and Lua UI.')
report=json.loads((root/'installation.json').read_text());target=game/'CrabeLoader.asi';mod=game/'mods/di2_example/main.lua'
if hashlib.sha256(target.read_bytes()).hexdigest()!=report['installed']['CrabeLoader.asi']:raise SystemExit('Installed ASI changed; refusing overwrite')
if mod.read_bytes()!=(root/'example/main.lua').read_bytes():raise SystemExit('Example was edited; preserving it without overwrite')
src=root/'build/Release/CrabeLoader.asi';pe=pefile.PE(str(src))
if pe.FILE_HEADER.Machine!=0x14c or b'CrabeLoaderBootstrap' not in {s.name for s in pe.DIRECTORY_ENTRY_EXPORT.symbols}:raise SystemExit('Invalid ASI')
backup=root/'Backups'/datetime.datetime.now().strftime('%Y%m%d-%H%M%S');backup.mkdir(parents=True)
shutil.copy2(target,backup/target.name);shutil.copy2(mod,backup/'example-main.lua')
changed=[]
try:
 for dest,source in [(mod,root/'ui_example.lua'),(target,src)]:
  tmp=dest.with_name(dest.name+'.update-temp');shutil.copy2(source,tmp)
  if hashlib.sha256(source.read_bytes()).digest()!=hashlib.sha256(tmp.read_bytes()).digest():raise RuntimeError('Staging mismatch')
  os.replace(tmp,dest);changed.append(dest)
except BaseException:
 for dest in changed:shutil.copy2(backup/('example-main.lua' if dest==mod else 'CrabeLoader.asi'),dest)
 raise
report['installed']['CrabeLoader.asi']=hashlib.sha256(target.read_bytes()).hexdigest()
report['ui_bridge']={'version':'0.12','backup':str(backup),'queued_console':True,'script_thread_onDraw':True,'native_draw_replay':True,'gameplay_tested':False}
(root/'installation.json').write_text(json.dumps(report,indent=2))
print('Installed v0.12 queued console + existing CrabeLoader ImGui bindings/replay + external UI demo. Backup:',backup)
