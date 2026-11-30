"""自作の拡張メモリーと独立スレッドの保護・実行を検証する。"""
import argparse
from pathlib import Path
import platform
import subprocess
import sys
import tempfile
sys.path.insert(0,str(Path(__file__).resolve().parents[1]/'tests'))
from native_test_support import native_tools
from build_extra_probe import build_probe


def check(port):
    native=Path(__file__).resolve().parents[1]
    clang,cc,_,host_flags,env,suffix=native_tools()
    def run(command):
        p=subprocess.run(list(map(str,command)),env=env,capture_output=True,text=True,encoding='utf-8',errors='replace',timeout=90)
        if p.returncode: raise RuntimeError(p.stdout+p.stderr+f'\n終了コード: {p.returncode}')
        return p.stdout
    with tempfile.TemporaryDirectory(prefix='orre-threads-') as directory:
        output=Path(directory); inputs=[native/'core'/f'{n}.c' for n in ['guest_window','guest_access','thread_stack','native_thread']]
        defines=['-DORRE_RUNTIME_BUILD','-DORRE_THREAD_TEST_STANDALONE']
        if sys.platform=='darwin':
            if platform.machine()!='arm64': raise RuntimeError('Apple ARM64の実行が必要です')
            obj,_,_=build_probe(clang,port,output/'probe','arm64-apple-macos11.0',native,native/'probes/thread_probe.c','thread_probe')
            inputs.append(obj); defines.append('-DORRE_CONVERTED_THREAD_PROBE')
        exe=output/('run'+suffix)
        run([cc,*host_flags,'-std=c11','-O2','-Wall','-Wextra','-Werror',*defines,'-I'+str(native/'core'),*inputs,native/'tests/thread_stacks_runner.c','-o',exe])
        print(run([exe]).strip())


if __name__=='__main__':
    p=argparse.ArgumentParser(description=__doc__); p.add_argument('--port',required=True)
    check(p.parse_args().port)
