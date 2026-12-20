from pathlib import Path
import re,struct,json,hashlib
import pefile
ROOT=Path(__file__).resolve().parent
SRC=Path(r'G:\GitHub\CrabeLoader\src')
bindings=re.findall(r'\{ "(lua\w+)",\s+"(\w+)",\s+(\d+)(?:,\s+(\d+))?\s*\}',(SRC/'infrastructure/lua_symbols.cpp').read_text())
profiles=(SRC/'domain/game_profile.cpp').read_text()
known=dict((n,int(a,16)) for n,a in re.findall(r'\{ "(lua\w+)",\s+(0x[0-9A-Fa-f]+)',profiles))
def scan(version):
    p=Path(fr'F:\Games\Disney Infinity - Gold Collection\Disney Infinity {version}.0\DisneyInfinity{version}.exe')
    raw=p.read_bytes(); pe=pefile.PE(data=raw); mem=pe.get_memory_mapped_image();base=pe.OPTIONAL_HEADER.ImageBase
    def locations(data,needle):
        start=0
        while True:
            at=data.find(needle,start)
            if at<0:return
            yield at;start=at+1
    def executable(rva):return any(s.VirtualAddress<=rva<s.VirtualAddress+max(s.Misc_VirtualSize,s.SizeOfRawData) and s.Characteristics&0x20000000 for s in pe.sections)
    rows=[]
    for name,wrapper,index,width in bindings:
        candidates=[]
        for string in locations(mem,wrapper.encode()+b'\0'):
            for ref in locations(mem,struct.pack('<I',base+string)):
                if ref%4 or ref+8>len(mem):continue
                fn=struct.unpack_from('<I',mem,ref+4)[0]-base
                if not executable(fn):continue
                calls=[];i=0;limit=int(width or 256)
                while i+5<=limit and fn+i+5<=len(mem):
                    if mem[fn+i]==0xe8:
                        target=fn+i+5+struct.unpack_from('<i',mem,fn+i+1)[0]
                        if 0<=target<len(mem)-16:
                            calls.append(target);i+=5;continue
                    i+=1
                target=calls[int(index)-1] if len(calls)>=int(index) else None
                record={'wrapper_rva':hex(fn),'target_rva':hex(target) if target is not None else None,'target_executable':executable(target) if target is not None else False}
                if record not in candidates:candidates.append(record)
        rows.append({'symbol':name,'wrapper':wrapper,'candidates':candidates,'di3_expected':hex(known[name]) if name in known else None})
    imports={e.dll.decode(errors='replace'):[i.name.decode(errors='replace') if i.name else str(i.ordinal) for i in e.imports] for e in getattr(pe,'DIRECTORY_ENTRY_IMPORT',[])}
    return {'path':str(p),'sha256':hashlib.sha256(raw).hexdigest(),'machine':hex(pe.FILE_HEADER.Machine),'timestamp':hex(pe.FILE_HEADER.TimeDateStamp),'image_base':hex(base),'image_size':hex(pe.OPTIONAL_HEADER.SizeOfImage),'imports':imports,'lua_candidates':rows,'warning':'Static candidates reproduce current byte-scanner rules; not validated function identities or calling conventions.'}
report={str(v):scan(v) for v in [2,3]}
(ROOT/'static-comparison.json').write_text(json.dumps(report,indent=2))
for v,data in report.items():
    resolved=sum(any(x['target_rva'] and x['target_executable'] for x in r['candidates']) for r in data['lua_candidates'])
    confirmed=sum(any(x['target_rva']==r['di3_expected'] for x in r['candidates']) for r in data['lua_candidates'])
    print(v,data['machine'],data['timestamp'],data['image_size'],'candidates',resolved,'/',len(bindings),'DI3 profile matches',confirmed)
    print('Graphics imports:',[n for n in data['imports'] if any(x in n.lower() for x in ['d3d','dxgi','dinput'])])
print('Saved',ROOT/'static-comparison.json')
