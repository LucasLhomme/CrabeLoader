from pathlib import Path
import sys,pefile
sys.path.insert(0,r'C:\Users\Kurar\.codex\visualizations\2026\09\19\01a0b763-cacf-7eb0-a8d4-4f4c2ba597f1\DI3ConverterValidation\YodaAnimationProbe\analysis_dependencies')
from capstone import Cs,CS_ARCH_X86,CS_MODE_32
pe=pefile.PE(r'F:\Games\Disney Infinity - Gold Collection\Disney Infinity 2.0\DisneyInfinity2.exe')
data=pe.get_memory_mapped_image();needle=bytes.fromhex('83 ff 06 0f 87 8c 00 00 00 ff 24 bd')
start=0;md=Cs(CS_ARCH_X86,CS_MODE_32)
out=[]
for i in md.disasm(data[0xc8dd70:0xc8de9f],0xc8dd70):out.append(f'{i.address:08x} {i.bytes.hex()} {i.mnemonic} {i.op_str}')
while True:
    at=data.find(needle,start)
    if at<0:break
    start=at+1;out.append('Dispatch RVA '+hex(at)+' target '+data[at+9+0xb3:at+9+0xb3+11].hex())
    for i in md.disasm(data[at-16:at+240],at-16):out.append(f'{i.address:08x} {i.mnemonic} {i.op_str}')
if not out:
    import re,struct
    for m in re.finditer(b'\xff\x24[\x85\x8d\x95\x9d\xa5\xad\xb5\xbd]',data):
        at=m.start();before=data[max(0,at-12):at]
        if b'\x83\xff\x06' in before or b'\x83\xfe\x06' in before:
            out.append('Candidate dispatch RVA '+hex(at))
            for i in md.disasm(data[at-12:at+235],at-12):out.append(f'{i.address:08x} {i.mnemonic} {i.op_str}')
    for m in re.finditer(rb'[\x20-\x7e]{5,}',data):
        if any(k in m.group().lower() for k in [b'/avlogo',b'/studiologos']):
            out.append('STRING '+hex(m.start())+' '+m.group().decode()[:140])
            addr=struct.pack('<I',pe.OPTIONAL_HEADER.ImageBase+m.start())
            pos=0
            while True:
                ref=data.find(addr,pos)
                if ref<0:break
                pos=ref+1
                if not any(s.VirtualAddress<=ref<s.VirtualAddress+s.Misc_VirtualSize and s.Characteristics&0x20000000 for s in pe.sections):continue
                out.append('XREF '+hex(ref))
                for i in md.disasm(data[ref-40:ref+180],ref-40):out.append(f'{i.address:08x} {i.mnemonic} {i.op_str}')
print('\n'.join(out) or 'No exact dispatcher matches')
Path(__file__).with_name('intro-disassembly.txt').write_text('\n'.join(out))
