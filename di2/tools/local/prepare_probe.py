from pathlib import Path
import json,pefile
root=Path(__file__).resolve().parent
report=json.loads((root/'static-comparison.json').read_text())['2']
pe=pefile.PE(report['path']);data=pe.get_memory_mapped_image()
lines=['#pragma once','#include <cstdint>','struct Candidate {const char* name; unsigned long rva; unsigned char bytes[16];};','static const Candidate candidates[] = {']
for row in report['lua_candidates']:
    choices={int(c['target_rva'],16) for c in row['candidates'] if c['target_rva'] and c['target_executable']}
    if not choices:raise SystemExit('No candidate: '+row['symbol'])
    for rva in sorted(choices):
        lines.append('{"%s",0x%x,{%s}},'%(row['symbol'],rva,','.join('0x%02x'%b for b in data[rva:rva+16])))
lines.append('};');(root/'candidates.h').write_text('\n'.join(lines))
print('Generated fingerprints for all candidates; ambiguous symbols remain explicitly unresolved')
