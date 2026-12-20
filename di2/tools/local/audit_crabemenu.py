from pathlib import Path
import re,json
root=Path(__file__).resolve().parent
dumps=Path(r'F:\Games\Disney Infinity - Gold Collection\Disney Infinity 2.0\di2-lua-dumps')
menu=Path(r'F:\Games\Disney Infinity - Gold Collection\Disney Infinity 3.0\mods\crabemenu')
files=sorted(dumps.glob('*.txt'),key=lambda p:p.stat().st_mtime)
if not files:raise SystemExit('No inventories')
pid=re.search(r'-p(\d+)-',files[-1].name).group(1)
files=[p for p in files if '-p'+pid+'-' in p.name]
functions={};completed=[]
for p in files:
 text=p.read_text()
 for line in text.splitlines():
  row=line.split('\t')
  if row[0]=='FUNCTION':functions[row[1]]=row[2]
 if '\nSTATUS\tcomplete' in text:completed.append({'file':p.name,'summary':next((x for x in text.splitlines() if x.startswith('SUMMARY')),None)})
native_names={m.group(1) for name in functions for m in [re.fullmatch(r'_G\["([A-Za-z_][A-Za-z_0-9]*)"\]',name)] if m}
refs={};wrappers=set()
for p in menu.rglob('*.lua'):
 text=p.read_text(encoding='utf-8-sig',errors='replace')
 for name in re.findall(r'\b((?:UI|Players|VirtualReader|Actor|Camera|RealmManager|KinematicState|World)_[A-Za-z_0-9]+)\s*\(',text):refs.setdefault(name,[]).append(str(p.relative_to(menu)))
 wrappers.update(re.findall(r'\b(?:Game|Crabe)(?:\.[A-Za-z_][A-Za-z_0-9]*)+',text))
out=root/'CrabeMenuCompatibility';out.mkdir(exist_ok=True)
report={'capture_pid':pid,'chunks':len(files),'function_paths':len(functions),'native_function_paths':sum(v=='native' for v in functions.values()),'completed_captures':completed,'direct_native_calls':{name:{'observed_in_di2':name in native_names,'files':sorted(set(paths))} for name,paths in sorted(refs.items())},'wrapper_references':sorted(wrappers),'limitations':'Text references are an initial audit, not a complete dependency graph. An observed function name does not validate its signature or behavior; an unobserved name is not proof of absence.'}
(out/'audit.json').write_text(json.dumps(report,indent=2))
(out/'di2-functions.txt').write_text('\n'.join(k+'\t'+v for k,v in sorted(functions.items())))
print(json.dumps({k:report[k] for k in ['capture_pid','chunks','function_paths','native_function_paths','completed_captures']},indent=2))
print('Direct native names observed:',sum(name in native_names for name in refs),'/',len(refs))
print('Wrapper references:',len(wrappers))
