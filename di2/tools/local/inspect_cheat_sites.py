from pathlib import Path
import sys,re,json,struct,pefile
sys.path.insert(0,r'C:\Users\Kurar\.codex\visualizations\2026\09\19\01a0b763-cacf-7eb0-a8d4-4f4c2ba597f1\DI3ConverterValidation\YodaAnimationProbe\analysis_dependencies')
from capstone import Cs,CS_ARCH_X86,CS_MODE_32
root=Path(__file__).resolve().parent/'CheatResearch';root.mkdir(exist_ok=True)
pe=pefile.PE(r'F:\Games\Disney Infinity - Gold Collection\Disney Infinity 2.0\DisneyInfinity2.exe');data=pe.get_memory_mapped_image();base=pe.OPTIONAL_HEADER.ImageBase
patterns={'damage':'F3 0F 58 45 08 F3 0F 10 4E 0C 0F 2F C1 57 F3 0F 11 46 08','hud':'85 C0 0F 84 ?? ?? ?? ?? F3 0F 10 40 08 F3 0F 5E 40 0C 0F 2F C8','editor':'0F B6 42 20 85 C0 74'}
md=Cs(CS_ARCH_X86,CS_MODE_32);out=[];report={}
for name,pattern in patterns.items():
 regex=b''.join(b'.' if x=='??' else re.escape(bytes.fromhex(x)) for x in pattern.split())
 sites=[m.start() for m in re.finditer(regex,data,re.S)];report[name]=[hex(s) for s in sites]
 for at in sites:
  out.append(name+' '+hex(at))
  for ins in md.disasm(data[at:at+120],at):out.append(f'{ins.address:08x} {ins.bytes.hex()} {ins.mnemonic} {ins.op_str}')
for text in ['System_TimerFrameDeltaSec','GameSpeed','TimeScale','SetTimeScale','Invulnerable','Unkillable','NotEnemyPerceivable']:
 matches=[m.start() for m in re.finditer(re.escape(text.encode()+b'\0'),data)]
 report[text]=[hex(s) for s in matches]
 if text=='System_TimerFrameDeltaSec':
  for s in matches:
   for m in re.finditer(re.escape(struct.pack('<I',base+s)),data):
    at=m.start()
    if at%4:continue
    fn=struct.unpack_from('<I',data,at+4)[0]-base
    if 0<fn<len(data) and any(sec.VirtualAddress<=fn<sec.VirtualAddress+sec.Misc_VirtualSize and sec.Characteristics&0x20000000 for sec in pe.sections):
     out.append('System_TimerFrameDeltaSec binding '+hex(fn))
     for ins in md.disasm(data[fn:fn+180],fn):out.append(f'{ins.address:08x} {ins.bytes.hex()} {ins.mnemonic} {ins.op_str}')
(root/'sites.json').write_text(json.dumps(report,indent=2));(root/'disassembly.txt').write_text('\n'.join(out));print(json.dumps(report,indent=2));print('\n'.join(out)[:11000])
