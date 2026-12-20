from pathlib import Path
import subprocess,hashlib,shutil,json,datetime,os
root=Path(__file__).resolve().parent
game=Path(r'F:\Games\Disney Infinity - Gold Collection\Disney Infinity 2.0')
running=subprocess.check_output(['tasklist','/FI','IMAGENAME eq DisneyInfinity2.exe','/FO','CSV','/NH'],text=True)
if 'disneyinfinity2.exe' in running.lower():raise SystemExit('Game is still running; no changes made')
report=json.loads((root/'installation.json').read_text());target=game/'CrabeLoader.asi'
if hashlib.sha256(target.read_bytes()).hexdigest()!=report['installed']['CrabeLoader.asi']:raise SystemExit('Installed ASI differs; refusing overwrite')
source=root/'Backups/20261130-004859/CrabeLoader.asi'
backup=root/'FailedD3D9'/datetime.datetime.now().strftime('%Y%m%d-%H%M%S');backup.mkdir(parents=True)
shutil.copy2(target,backup/target.name);shutil.copy2(game/'di2-probe.log',backup/'di2-probe.log')
tmp=game/'CrabeLoader.asi.restore-temp';shutil.copy2(source,tmp)
if hashlib.sha256(source.read_bytes()).digest()!=hashlib.sha256(tmp.read_bytes()).digest():raise SystemExit('Restore copy mismatch')
os.replace(tmp,target)
report['installed']['CrabeLoader.asi']=hashlib.sha256(target.read_bytes()).hexdigest()
report['renderer_rollback']={'restored':'0.7','failed_evidence':str(backup),'reason':'Discovery device failed repeatedly with D3DERR_DEVICELOST before render hooks installed'}
(root/'installation.json').write_text(json.dumps(report,indent=2))
print('Restored working v0.7 (intro skip and resumable inventory, no D3D9 overlay). Saved failure evidence:',backup)
