from pathlib import Path
import subprocess,shutil,hashlib,json,os,datetime
root=Path(__file__).resolve().parent
game=Path(r'F:\Games\Disney Infinity - Gold Collection\Disney Infinity 2.0')
running=subprocess.check_output(['tasklist','/FI','IMAGENAME eq DisneyInfinity2.exe','/FO','CSV','/NH'],text=True)
if 'disneyinfinity2.exe' in running.lower():raise SystemExit('GAME_RUNNING: close 2.0 before installing the external mod test.')
report=json.loads((root/'installation.json').read_text())
target=game/'CrabeLoader.asi';example=game/'mods/di2_example'
if example.exists():raise SystemExit('Example already exists; refusing overwrite')
if hashlib.sha256(target.read_bytes()).hexdigest()!=report['installed']['CrabeLoader.asi']:raise SystemExit('Installed ASI changed; refusing overwrite')
backup=root/'Backups'/datetime.datetime.now().strftime('%Y%m%d-%H%M%S');backup.mkdir(parents=True)
shutil.copy2(target,backup/target.name)
tmp=game/'CrabeLoader.asi.update-temp';src=root/'build/Release/CrabeLoader.asi'
shutil.copy2(src,tmp)
if hashlib.sha256(tmp.read_bytes()).digest()!=hashlib.sha256(src.read_bytes()).digest():raise SystemExit('Copy mismatch')
try:
    shutil.copytree(root/'example',example)
    os.replace(tmp,target)
except BaseException:
    if example.exists():shutil.move(str(example),str(backup/'partial-example'))
    raise
report['installed']['CrabeLoader.asi']=hashlib.sha256(target.read_bytes()).hexdigest()
report['external_example']={'version':'0.4','path':str(example),'gameplay_tested':False,'backup':str(backup)}
(root/'installation.json').write_text(json.dumps(report,indent=2))
print('Installed v0.4 and mods/di2_example; previous ASI backed up at',backup)
