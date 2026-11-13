"""Inspect PE imports/exports without loading either DLL or calling game code."""
from pathlib import Path
import struct, json, sys
ROOT=Path(__file__).resolve().parent
class PE:
    def __init__(self,path):
        self.b=Path(path).read_bytes();p=self.u32(0x3c)
        assert self.b[p:p+4]==b'PE\0\0'
        assert self.u16(p+4)==0x8664
        n=self.u16(p+6);size=self.u16(p+20);opt=p+24
        assert self.u16(opt)==0x20b
        self.directories=[struct.unpack_from('<II',self.b,opt+112+i*8) for i in range(16)]
        self.sections=[struct.unpack_from('<IIII',self.b,opt+size+i*40+8) for i in range(n)]
    def u16(self,p):return struct.unpack_from('<H',self.b,p)[0]
    def u32(self,p):return struct.unpack_from('<I',self.b,p)[0]
    def offset(self,rva):
        for vsize,va,rawsize,raw in self.sections:
            if va<=rva<va+max(vsize,rawsize):return raw+rva-va
        raise ValueError(f'unmapped RVA {rva:x}')
    def string(self,rva):
        p=self.offset(rva);return self.b[p:self.b.index(0,p)].decode('ascii')
    def exports(self):
        p=self.offset(self.directories[0][0]);n=self.u32(p+24);names=self.offset(self.u32(p+32))
        return {self.string(self.u32(names+i*4)) for i in range(n)}
    def imports(self):
        p=self.offset(self.directories[1][0]);out={}
        while self.u32(p) or self.u32(p+12):
            name=self.string(self.u32(p+12));thunks=self.offset(self.u32(p) or self.u32(p+16));entries=[]
            while (value:=struct.unpack_from('<Q',self.b,thunks)[0]):
                entries.append('#'+str(value&0xffff) if value>>63 else self.string(value+2));thunks+=8
            out[name]=entries;p+=20
        return out
helper=ROOT/'fd_experiment_anywhere/Scripts/fd_experiment_anywhere_v04.dll'
runtime=Path(sys.argv[1]) if len(sys.argv)>1 else ROOT/'ue4ss-runtime/ue4ss/UE4SS.dll'
imports=PE(helper).imports();exports=PE(runtime).exports()
required=next(v for k,v in imports.items() if k.lower()=='ue4ss.dll')
missing=sorted(set(required)-exports)
report={'passed':not missing,'process_calls':False,'dll_loading':False,'ue4ss_import_count':len(required),'missing_exports':missing,'import_libraries':list(imports),'runtime_size':runtime.stat().st_size}
(ROOT/'native-import-verification.json').write_text(json.dumps(report,indent=2)+'\n',encoding='utf-8')
print(json.dumps(report,indent=2))
if missing:raise SystemExit(1)
