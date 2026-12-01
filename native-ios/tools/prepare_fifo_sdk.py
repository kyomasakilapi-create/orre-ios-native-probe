"""自作32bit SDK呼出しをBE出力アダプターへ静的接続する。全ゲーム関数表とは別。"""
import hashlib
import json
import re
from pathlib import Path
import subprocess
from build_extra_probe import build_probe
from extra_data import replace_symbols
from symbol_bindings import parse_signature

SIGNATURES={
    'GXInit':('ptr',('ptr','i32')),
    'GXAbortFrame':('void',()),
    'GXInitFifoBase':('void',('ptr','ptr','i32')),'GXInitFifoPtrs':('void',('ptr',)*3),
    'GXInitFifoLimits':('void',('ptr','i32','i32')),'GXSetCPUFifo':('void',('ptr',)),
    'GXSetGPFifo':('void',('ptr',)),'GXGetCPUFifo':('ptr',()),'GXGetGPFifo':('ptr',()),
    'GXGetFifoPtrs':('void',('ptr',)*3),'GXGetFifoBase':('ptr',('ptr',)),
    'GXGetFifoSize':('i32',('ptr',)),'GXGetFifoLimits':('void',('ptr',)*3),
    'GXGetGPStatus':('void',('ptr',)*5),'GXGetFifoStatus':('void',('ptr',)*7),
    'GXSaveCPUFifo':('void',('ptr',)),'GXSaveGPFifo':('void',('ptr',)),
    'GXSetBreakPtCallback':('ptr',('ptr',)),'GXEnableBreakPt':('void',('ptr',)),
    'GXDisableBreakPt':('void',()),'GXFlush':('void',())}

def prepare(clang,port,output,target,native):
    output=Path(output);native=Path(native)
    obj,registry,pool=build_probe(clang,port,output,target,native,native/'probes/fifo_sdk_probe.c','fifo_sdk',False,'orre_fifo_sdk_extra')
    text=(output/'ios.ll').read_text(encoding='utf-8');seen=set()
    for line in text.splitlines():
        if not line.startswith('declare '):continue
        name,signature=parse_signature(line)
        if name in SIGNATURES:
            assert (signature.result.kind,tuple(p.kind for p in signature.arguments))==SIGNATURES[name],name
            seen.add(name)
    assert seen==set(SIGNATURES)
    aliases={name:'orre_xd_'+name for name in SIGNATURES}
    mmio={}
    for width in (16,32):
        name=f'colo_mmio_read{width}'
        if not re.search(rf'^declare i{width} @{name}\(i32\)$',text,re.M):
            raise RuntimeError(f'MMIO読出しの変換型が不一致: {name}')
        mmio[name]=f'orre_xd_mmio_read{width}'
    (output/'ios.ll').write_text(replace_symbols(text,{**aliases,**mmio}),encoding='utf-8',newline='\n')
    p=subprocess.run([str(clang),'--no-default-config','--target='+target,'-O2','-Wno-override-module','-c',str(output/'ios.ll'),'-o',str(obj)],capture_output=True)
    if p.returncode:raise RuntimeError(p.stderr.decode('utf-8',errors='replace'))
    result={'対象':target,'SDK数':len(SIGNATURES),'全て型一致':True,'呼出名':aliases,'MMIO読出し':mmio,
            '入力SHA256':hashlib.sha256((native/'probes/fifo_sdk_probe.c').read_bytes()).hexdigest(),
            '静的オブジェクトSHA256':hashlib.sha256(obj.read_bytes()).hexdigest(),
            '範囲':'自作32bit Cから型を照合したSDKアダプターへ直接接続。原作全ゲーム関数表は別途接続'}
    (output/'sdk-prepare-report.json').write_text(json.dumps(result,ensure_ascii=False,indent=2)+'\n',encoding='utf-8')
    return result
