"""合成ISOと自作SDK呼出しで、OS基盤・DVDサービスを検証する。"""
import argparse
from pathlib import Path
import platform
import subprocess
import sys
import tempfile
sys.path.insert(0,str(Path(__file__).resolve().parents[1]/'tests'))
from native_test_support import native_tools
from test_disc_reference import image
from build_extra_probe import build_probe


def check(library,port=None, *, both_titles=False):
    native=Path(__file__).resolve().parents[1]
    clang,cc,flags,host_flags,env,suffix=native_tools()
    def run(command):
        r=subprocess.run(list(map(str,command)),env=env,capture_output=True,text=True,encoding='utf-8',errors='replace',timeout=90)
        if r.returncode: raise RuntimeError(r.stdout+r.stderr)
        return r.stdout
    library=Path(library).absolute()
    if sys.platform=='win32': env['PATH']=str(library.parent)+';'+env['PATH']
    else: env['DYLD_LIBRARY_PATH']=str(library.parent)
    with tempfile.TemporaryDirectory(prefix='orre-runtime-') as directory:
        output = Path(directory)
        fixture = image()
        if both_titles:
            discs = [output / 'synthetic-xd.iso', output / 'synthetic-colosseum.iso']
            for target, game_id in zip(discs, (b'GXXE01', b'GC6E01')):
                target.write_bytes(game_id + fixture[6:])
        else:
            discs = [output / 'synthetic.iso']
            discs[0].write_bytes(fixture)
        inputs=[native/'core'/f'{name}.c' for name in ['guest_window','guest_access','runtime_core','host_clock','dvd_services','function_dispatch','extra_image']]
        defines=['-DORRE_RUNTIME_BUILD','-DORRE_RUNTIME_TEST_STANDALONE']
        if port:
            if sys.platform!='darwin' or platform.machine()!='arm64': raise RuntimeError('変換済みSDK試験はApple ARM64 Mac専用です')
            obj,registry,_=build_probe(clang,port,output/'probe','arm64-apple-macos11.0',native,native/'probes/runtime_probe.c','runtime_probe',registry_name='orre_runtime_extra')
            assembly=output/'stack.o'
            run([clang,'--no-default-config','--target=arm64-apple-macos11.0','-c',native/'core/guest_stack_arm64.S','-o',assembly])
            inputs += [obj,registry,assembly,native/'core/guest_stack.c']; defines+=['-DORRE_CONVERTED_RUNTIME_PROBE']
        exe=output/('check'+suffix)
        run([cc,*host_flags,'-std=c11','-O2','-Wall','-Wextra','-Werror',*defines,'-I'+str(native/'core'),*inputs,native/'tests/runtime_services_runner.c',library,'-o',exe])
        result = run([exe,*discs]).strip()
        print(result)
        return result


if __name__=='__main__':
    p=argparse.ArgumentParser(description=__doc__);p.add_argument('--library',required=True);p.add_argument('--port')
    args=p.parse_args();check(args.library,args.port)
