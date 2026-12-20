from pathlib import Path
import subprocess,shutil,json,hashlib,pefile
root=Path(__file__).resolve().parent
game=Path(r'F:\Games\Disney Infinity - Gold Collection\Disney Infinity 2.0')
files={'CrabeLoader.asi':root/'build/Release/CrabeLoader.asi','dinput8.dll':Path(r'F:\DisneyInfinityPortalTest\CrabeLoaderRepoBuild\Release\dinput8.dll')}
running=subprocess.check_output(['tasklist','/FI','IMAGENAME eq DisneyInfinity2.exe','/FO','CSV','/NH'],text=True)
if 'disneyinfinity2.exe' in running.lower():raise SystemExit('2.0 is running; nothing installed. Close it before installation.')
for name,src in files.items():
    if (game/name).exists():raise SystemExit('Existing file preserved; refusing overwrite: '+str(game/name))
    pe=pefile.PE(str(src))
    if pe.FILE_HEADER.Machine!=0x14c:raise SystemExit('Not Win32: '+str(src))
    exports={s.name.decode() for s in pe.DIRECTORY_ENTRY_EXPORT.symbols if s.name}
    required='CrabeLoaderBootstrap' if name.endswith('.asi') else 'DirectInput8Create'
    if required not in exports:raise SystemExit('Missing export: '+required)
exe=game/'DisneyInfinity2.exe'
expected=json.loads((root/'static-comparison.json').read_text())['2']['sha256']
if hashlib.sha256(exe.read_bytes()).hexdigest()!=expected:raise SystemExit('Executable changed; refusing install')
copied=[]
try:
    for name,src in files.items():
        shutil.copy2(src,game/name);copied.append(game/name)
        if hashlib.sha256(src.read_bytes()).digest()!=hashlib.sha256((game/name).read_bytes()).digest():raise RuntimeError('Copy verification failed')
except BaseException:
    for p in copied:
        if p.resolve().parent==game.resolve():p.unlink()
    raise
report={'installed':{name:hashlib.sha256(src.read_bytes()).hexdigest() for name,src in files.items()},'log':str(game/'di2-probe.log'),'full_loader':False,'gameplay_tested':False}
(root/'installation.json').write_text(json.dumps(report,indent=2))
print(json.dumps(report,indent=2))
