"""変換コードで、全スレッド待機中のタイマー起床を検証する。"""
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
    native=Path(__file__).resolve().parents[1]; clang,cc,_,flags,env,suffix=native_tools()
    def run(command):
        p=subprocess.run(list(map(str,command)),env=env,capture_output=True,text=True,encoding='utf-8',errors='replace',timeout=30)
        if p.returncode: raise RuntimeError(p.stdout+p.stderr+f'\n終了コード: {p.returncode}')
        return p.stdout
    with tempfile.TemporaryDirectory(prefix='orre-idle-') as directory:
        output=Path(directory)
        inputs=[native/'core'/f'{n}.c' for n in ['guest_window','guest_access','runtime_core','host_clock','extra_image','function_dispatch','thread_stack','native_thread','os_context','os_threads','os_alarm']]
        defines=['-DORRE_RUNTIME_BUILD','-DORRE_IDLE_TEST_STANDALONE']
        if sys.platform=='darwin':
            if platform.machine()!='arm64': raise RuntimeError('Apple ARM64での実行が必要です')
            obj,registry,_=build_probe(clang,port,output/'probe','arm64-apple-macos11.0',native,native/'probes/idle_probe.c','idle_probe',registry_name='orre_idle_extra')
            assembly=output/'stack.o'; run([clang,'--no-default-config','--target=arm64-apple-macos11.0','-c',native/'core/guest_stack_arm64.S','-o',assembly])
            inputs += [obj,registry,assembly,native/'core/guest_stack.c']; defines.append('-DORRE_CONVERTED_IDLE_PROBE')
        exe=output/('run'+suffix)
        run([cc,*flags,'-std=c11','-O2','-Wall','-Wextra','-Werror',*defines,'-I'+str(native/'core'),*inputs,native/'tests/idle_runner.c','-o',exe])
        print(run([exe]).strip())


if __name__=='__main__':
    p=argparse.ArgumentParser(description=__doc__); p.add_argument('--port',required=True)
    check(p.parse_args().port)
