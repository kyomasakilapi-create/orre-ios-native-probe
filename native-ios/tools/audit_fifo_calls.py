"""固定552単位のFIFO SDK宣言と直接callを照合する。接続・実行の成功とは区別する。"""
import argparse
import hashlib
import json
from pathlib import Path
import re
from symbol_bindings import parse_signature


def audit(root,output):
    root=Path(root).resolve();original=root/'build/native-ios-xd-audit'
    plan=json.loads((root/'build/native-ios-xd-link-prepared/manifest.json').read_text(encoding='utf-8'))
    pins=json.loads(Path(__file__).with_name('metal-renderer-pins.json').read_text(encoding='utf-8'))
    sdk_headers={}
    for name in ('ext/dolphin_sdk/include/dolphin/gx/GXFifo.h','ext/dolphin_sdk/include/dolphin/gx/GXManage.h'):
        data=(root/'build/native-port-xd-pin'/name).read_bytes().replace(b'\r\n',b'\n')
        digest=hashlib.sha256(data).hexdigest();assert digest==pins['ファイル'][name]['SHA256']
        sdk_headers[name]=digest
    expected={
        'GXInit':('ptr',('ptr','i32')),'GXInitFifoBase':('void',('ptr','ptr','i32')),
        'GXInitFifoPtrs':('void',('ptr',)*3),'GXInitFifoLimits':('void',('ptr','i32','i32')),
        'GXGetFifoPtrs':('void',('ptr',)*3),'GXGetFifoBase':('ptr',('ptr',)),
        'GXGetFifoSize':('i32',('ptr',)),'GXGetFifoLimits':('void',('ptr',)*3),
        'GXGetCPUFifo':('ptr',()),'GXGetGPFifo':('ptr',()),
        'GXSetCPUFifo':('void',('ptr',)),'GXSetGPFifo':('void',('ptr',)),
        'GXSaveCPUFifo':('void',('ptr',)),'GXSaveGPFifo':('void',('ptr',)),
        'GXEnableBreakPt':('void',('ptr',)),'GXDisableBreakPt':('void',()),
        'GXSetBreakPtCallback':('ptr',('ptr',)),'GXGetGPStatus':('void',('ptr',)*5),
        'GXGetFifoStatus':('void',('ptr',)*7),'GXFlush':('void',()),'GXAbortFrame':('void',())}
    rows={name:{'宣言/定義':[],'直接call':[]} for name in expected}
    mmio_reads=[]
    assert len(plan['単位別'])==552
    for unit in plan['単位別']:
        path=(original/unit['単位']/'ios.ll').resolve();assert path.is_relative_to(original)
        data=path.read_bytes();assert hashlib.sha256(data).hexdigest()==unit['元IRのSHA256']
        for line in data.decode('utf-8').splitlines():
            read=re.search(r'\bcall i(8|16|32) @colo_mmio_read\1\(i32 (?:noundef )?([^,)]+)\)',line)
            if read:
                operand=read[2].strip()
                address=f'0x{int(operand)&0xffffffff:08X}' if re.fullmatch(r'-?\d+',operand) else None
                mmio_reads.append({'単位':unit['単位'],'幅':int(read[1]),'固定アドレス':address})
            match=re.search(r'@([A-Za-z_][A-Za-z_0-9]*)\(',line)
            if not match or match[1] not in expected:continue
            if line.startswith(('declare ','define ')):kind='宣言/定義'
            elif re.search(r'\bcall\b',line[:match.start()]):kind='直接call'
            else:continue
            name,sig=parse_signature(line)
            actual=(sig.result.kind,tuple(a.kind for a in sig.arguments))
            rows[name][kind].append({'単位':unit['単位'],'IR SHA256':unit['元IRのSHA256'],'戻り値':actual[0],
                                    '引数型':list(actual[1]),'SDK型と一致':actual==expected[name]})
    used={name for name,row in rows.items() if row['宣言/定義'] or row['直接call']}
    result={'対象単位数':552,'全IRのSHA256照合':True,'SDKヘッダー固定コミット':pins['固定コミット'],'SDKヘッダーSHA256':sdk_headers,'対象SDK数':len(expected),'参照されたSDK数':len(used),
            '直接call総数':sum(len(row['直接call']) for row in rows.values()),
            'MMIO読出し':mmio_reads,
            '全て一致':all(r['SDK型と一致'] for name in used for key in ('宣言/定義','直接call') for r in rows[name][key]),
            '対象':{name:{'期待戻り値':expected[name][0],'期待引数型':list(expected[name][1]),'参照あり':name in used,**row} for name,row in rows.items()},
            '範囲':'固定版の実IRに対する静的な呼出型照合。FIFO基盤の実行試験と別。全ゲームSDKへの接続・関数表の切替は未実施',
            '残作業':'BEポインター/出力フラグ、retailコールバックアドレス、MMIO読取、エラー時停止とSDK APIへの適応。未解決522件の削減とは扱わない'}
    Path(output).write_text(json.dumps(result,ensure_ascii=False,indent=2)+'\n',encoding='utf-8',newline='\n')
    print(json.dumps({k:v for k,v in result.items() if k!='対象'},ensure_ascii=False,indent=2))
    return result


if __name__=='__main__':
    p=argparse.ArgumentParser(description=__doc__);p.add_argument('--root',required=True);p.add_argument('--output',required=True)
    a=p.parse_args();audit(a.root,a.output)
