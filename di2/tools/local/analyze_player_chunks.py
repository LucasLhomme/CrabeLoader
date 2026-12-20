from pathlib import Path
import sys,json
sys.path.insert(0,r'F:\DisneyInfinityPortalTest\CharacterRestorationResearch\Alice')
from compare_config import Chunk,decode_tables
root=Path(__file__).resolve().parent/'PlayerResearch'
ops='MOVE LOADK LOADBOOL LOADNIL GETUPVAL GETGLOBAL GETTABLE SETGLOBAL SETUPVAL SETTABLE NEWTABLE SELF ADD SUB MUL DIV MOD POW UNM NOT LEN CONCAT JMP EQ LT LE TEST TESTSET CALL TAILCALL RETURN FORLOOP FORPREP TFORLOOP SETLIST CLOSE CLOSURE VARARG'.split()
out=[]
for f in root.glob('*.lua'):
 p=Chunk(f.read_bytes()).read()
 def walk(p,path):
  constants=[c['value'] for c in p['constants']]
  matches=[v for v in constants if isinstance(v,str) and any(k in v for k in ['ChangeAvatar','ForceAvatar','AvatarLevelUp','SetAvatarProgression','GetAvatarLevel','PerformRespec'])]
  if matches:
   out.append('\n'+f.name+' '+path+' args '+str(p['flags'])+' matches '+str(matches))
   for pc,x in enumerate(p['instructions']):
    op=x&63;a=(x>>6)&255;b=x>>23;c=(x>>14)&511;bx=x>>14
    def rk(v):return repr(constants[v-256]) if v>=256 and v-256<len(constants) else 'r'+str(v)
    detail=''
    if op in [1,5,7] and bx<len(constants):detail=repr(constants[bx])
    elif op in [6,9,11,23,24,25]:detail='B='+rk(b)+' C='+rk(c)
    out.append(f'{pc:04} {ops[op]:10} A={a} B={b} C={c} {detail}')
  for i,child in enumerate(p['prototypes']):walk(child,path+'/'+str(i))
 walk(p,'root')
 if 'virtualreaderdata' in f.name:
  try:
   tables=decode_tables(p,True)
   (root/'decoded-roster-tables.json').write_text(json.dumps(tables,indent=2,default=str))
  except Exception as e:out.append('TABLE DECODER '+str(e))
(root/'player-call-disassembly.txt').write_text('\n'.join(out))
print('\n'.join(out)[:18000])
