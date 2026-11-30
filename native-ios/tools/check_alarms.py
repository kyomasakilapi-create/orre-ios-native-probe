"""自作のOSアラームと文脈情報を、仮想時計と実時計の両方で検証する。"""
from pathlib import Path
import subprocess
import sys
import tempfile
sys.path.insert(0,str(Path(__file__).resolve().parents[1]/'tests'))
from native_test_support import native_tools


def check():
    native=Path(__file__).resolve().parents[1]; _,cc,_,flags,env,suffix=native_tools()
    def run(command):
        p=subprocess.run(list(map(str,command)),env=env,capture_output=True,text=True,encoding='utf-8',errors='replace',timeout=30)
        if p.returncode: raise RuntimeError(p.stdout+p.stderr+f'\n終了コード: {p.returncode}')
        return p.stdout
    with tempfile.TemporaryDirectory(prefix='orre-alarms-') as directory:
        exe=Path(directory)/('run'+suffix)
        inputs=[native/'core'/f'{n}.c' for n in ['guest_window','guest_access','runtime_core','host_clock','os_context','os_alarm','function_dispatch','extra_image']]
        run([cc,*flags,'-std=c11','-O2','-Wall','-Wextra','-Werror','-DORRE_RUNTIME_BUILD','-DORRE_ALARM_TEST_STANDALONE','-I'+str(native/'core'),*inputs,native/'tests/alarms_runner.c','-o',exe])
        print(run([exe]).strip())


if __name__=='__main__': check()
