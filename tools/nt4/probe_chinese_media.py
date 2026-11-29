#!/usr/bin/env python3
"""Inspect ISO9660 directories over verified HTTP ranges; never execute media files.

Full ISO hashes in the input are archive metadata, not verified by this probe.
"""
import argparse
import urllib.request,urllib.parse,json,struct,concurrent.futures,hashlib,pathlib

def records(data):
 out=[]; pos=0
 while pos<len(data):
  n=data[pos]
  if not n:pos=(pos//2048+1)*2048;continue
  r=data[pos:pos+n]
  if len(r)<34:raise ValueError('Short directory record')
  name=r[33:33+r[32]].decode('ascii')
  if name not in ['\x00','\x01']:
   out.append({'name':name.split(';')[0],'extent':struct.unpack_from('<I',r,2)[0], 'size':struct.unpack_from('<I',r,10)[0],'directory':bool(r[25]&2)})
  pos+=n
 return out

def probe(item):
 f=item['files'][0]
 url='https://archive.org/download/'+item['id']+'/'+urllib.parse.quote(f['name'])
 ranges=[]
 def fetch(start,size):
  for attempt in range(3):
   try:
    request=urllib.request.Request(url,headers={'Range':f'bytes={start}-{start+size-1}'})
    with urllib.request.urlopen(request,timeout=35) as r:
     header=r.headers.get('Content-Range','')
     if r.status!=206 or not header.startswith(f'bytes {start}-{start+size-1}/'):raise ValueError('Bad range '+header)
     data=r.read(size+1)
     if len(data)!=size:raise ValueError('Bad length')
    ranges.append({'offset':start,'length':size,'sha256':hashlib.sha256(data).hexdigest(),'content_range':header})
    return data
   except Exception:
    if attempt==2:raise
 first=fetch(0,1024*1024)
 pvd=first[32768:34816]
 assert pvd[:7]==b'\x01CD001\x01'
 root_off=struct.unpack_from('<I',pvd,158)[0]*2048
 root_size=struct.unpack_from('<I',pvd,166)[0]
 root=records(first[root_off:root_off+root_size] if root_off+root_size<=len(first) else fetch(root_off,root_size))
 directories={}
 for entry in root:
  if entry['directory'] and entry['name'] in ['I386','ALPHA','MIPS','PPC','LANGPACK']:
   start,size=entry['extent']*2048,entry['size']
   directories[entry['name']]=records(first[start:start+size] if start+size<=len(first) else fetch(start,size))
 result={'id':item['id'],'title':item['title'],'url':url,'archive_file_metadata':f,'volume_id':pvd[40:72].decode().strip(),'root':root,'directories':directories,'ranges':ranges,'verification':'HTTP-range metadata inspection only; complete ISO not downloaded or hashed'}
 result['directories'] = {name: {'entry_count': len(entries), 'selected_entries': [e for e in entries if e['name'] in ['SETUPLDR', 'NTOSKRNL.EXE', 'TXTSETUP.SIF', 'SIMSUN.TT_', 'SIMHEI.TT_', 'SCHINESE.INF', 'TCHINESE.INF', 'C_936.NLS']]} for name, entries in directories.items()}
 print(item['id'],result['volume_id'],[x['name'] for x in root],flush=True)
 return result

if __name__=='__main__':
 parser=argparse.ArgumentParser(description=__doc__)
 parser.add_argument('--candidates',type=pathlib.Path,default=pathlib.Path('media/nt4/chinese-candidates.json'))
 parser.add_argument('--output',type=pathlib.Path,default=pathlib.Path('docs/nt4-chinese-media-probes.json'))
 args=parser.parse_args()
 items=json.loads(args.candidates.read_text())
 with concurrent.futures.ThreadPoolExecutor(max_workers=5) as ex:
  results=list(ex.map(probe,items))
 args.output.parent.mkdir(parents=True,exist_ok=True)
 args.output.write_text(json.dumps(results,indent=2,ensure_ascii=False)+'\n')
