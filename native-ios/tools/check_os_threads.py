"""変換後のSDK呼出しで、協調スレッドの切替と終了を実行検証する。"""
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
        p=subprocess.run(list(map(str,command)),env=env,capture_output=True,text=True,encoding='utf-8',errors='replace',timeout=30)
        if p.returncode: raise RuntimeError(p.stdout+p.stderr+f'\n終了コード: {p.returncode}')
        return p.stdout
    with tempfile.TemporaryDirectory(prefix='orre-os-threads-') as directory:
        output=Path(directory)
        inputs=[native/'core'/f'{n}.c' for n in ['guest_window','guest_access','runtime_core','host_clock','extra_image','function_dispatch','thread_stack','native_thread','os_context','os_threads']]
        defines=['-DORRE_RUNTIME_BUILD','-DORRE_OS_THREADS_TEST_STANDALONE']
        if sys.platform=='darwin':
            if platform.machine()!='arm64': raise RuntimeError('Apple ARM64での実行が必要です')
            obj,registry,_=build_probe(clang,port,output/'probe','arm64-apple-macos11.0',native,native/'probes/os_threads_probe.c','os_threads_probe',registry_name='orre_threads_extra')
            assembly=output/'stack.o'
            run([clang,'--no-default-config','--target=arm64-apple-macos11.0','-c',native/'core/guest_stack_arm64.S','-o',assembly])
            inputs += [obj,registry,assembly,native/'core/guest_stack.c']; defines.append('-DORRE_CONVERTED_OS_THREADS_PROBE')
        exe=output/('run'+suffix)
        run([cc,*host_flags,'-std=c11','-O2','-Wall','-Wextra','-Werror',*defines,'-I'+str(native/'core'),*inputs,native/'tests/os_threads_runner.c','-o',exe])
        print(run([exe]).strip())


if __name__=='__main__':
    p=argparse.ArgumentParser(description=__doc__); p.add_argument('--port',required=True)
    check(p.parse_args().port)
