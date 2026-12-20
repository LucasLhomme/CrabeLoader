"""Convert trusted Catalyst compact kit into an offline VAO fixture; no game writes."""
import argparse, hashlib, json, zipfile
from pathlib import Path
p=argparse.ArgumentParser(); p.add_argument('kit'); p.add_argument('output'); a=p.parse_args()
out=Path(a.output); out.mkdir(parents=True,exist_ok=False)
entries=[]
with zipfile.ZipFile(a.kit) as z:
    for group in json.loads(z.read('CompactKit/changes.json')):
        if group['loose']: continue
        for member, item in group['files'].items():
            data=z.read('CompactKit/'+item['path'])
            if hashlib.sha256(data).hexdigest()!=item['hash']: raise ValueError(member)
            name=f'payload/{len(entries):03d}.bin'; dest=out/name; dest.parent.mkdir(exist_ok=True); dest.write_bytes(data)
            entries.append(dict(archive=group['archive'],member=member,file=name,sha256=item['hash'],stockSha256=group['stock']))
(out/'vao.json').write_text(json.dumps(dict(schema=1,entries=entries),indent=2))
print(len(entries),'verified members')
