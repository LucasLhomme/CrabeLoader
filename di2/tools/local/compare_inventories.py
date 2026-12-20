from pathlib import Path
import json,shutil
root=Path(__file__).resolve().parent/'InventoryComparison';root.mkdir(exist_ok=True)
source=Path(r'F:\Games\Disney Infinity - Gold Collection\Disney Infinity 2.0\di2-lua-dumps')
files=sorted(source.glob('*-gameplay.txt'))
if len(files)<2:raise SystemExit('Need two gameplay captures')
def read(p):
    rows=[line.split('\t') for line in p.read_text().splitlines() if line.startswith('FUNCTION\t')]
    return {r[1]:{'kind':r[2],'source':r[3],'line':r[4]} for r in rows}
menu,toy=files[0],files[-1];a,b=read(menu),read(toy)
for p in files:shutil.copy2(p,root/p.name)
union={**a,**b}
report={'menu_capture':str(menu),'toybox_capture':str(toy),'menu_functions':len(a),'toybox_functions':len(b),'union_functions':len(union),'native_union':sum(v['kind']=='native' for v in union.values()),'toybox_only':sorted(b.keys()-a.keys()),'menu_only':sorted(a.keys()-b.keys()),'summaries':{p.name:p.read_text().splitlines()[-1] for p in files},'warning':'Both captures may be truncated. Differences can reflect traversal limits or initialization timing, not game-mode exclusivity.'}
(root/'comparison.json').write_text(json.dumps(report,indent=2))
(root/'function-list.txt').write_text('\n'.join(k+'\t'+v['kind'] for k,v in sorted(union.items())))
print(json.dumps({k:v for k,v in report.items() if k not in ['menu_only','toybox_only']},indent=2))
print('Toy Box newly observed:',len(report['toybox_only']))
print('\n'.join(report['toybox_only'][:12]))
