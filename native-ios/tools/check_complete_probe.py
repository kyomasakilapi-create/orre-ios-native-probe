"""アプリと同じC入口で、変換コードと全SDK試験を同じプロセスで実行する。"""
import argparse
from pathlib import Path
import platform
import subprocess
import sys
import tempfile
sys.path.insert(0,str(Path(__file__).resolve().parents[1]/'tests'))
from native_test_support import native_tools
from build_game_objects import build_all
from build_extra_probe import build_probe
from test_disc_reference import image


def check(port,subset,library):
    if sys.platform!='darwin' or platform.machine()!='arm64': raise RuntimeError('Apple ARM64での実行が必要です')
    native=Path(__file__).resolve().parents[1];clang,cc,_,flags,env,_=native_tools()
    library=Path(library).resolve();env['DYLD_LIBRARY_PATH']=str(library.parent)
    def run(command):
        p=subprocess.run(list(map(str,command)),env=env,capture_output=True,text=True,encoding='utf-8',errors='replace',timeout=60)
        if p.returncode: raise RuntimeError(p.stdout+p.stderr+f'\n終了コード: {p.returncode}')
        return p.stdout
    with tempfile.TemporaryDirectory(prefix='orre-complete-') as directory:
        output=Path(directory);disc=output/'synthetic.iso';disc.write_bytes(image())
        inputs=build_all(clang,port,subset,output/'game','arm64-apple-macos11.0',native)
        probes=[('extra_probe','orre_compiled_extra',False),('variadic_probe','orre_variadic_extra',True),
                ('runtime_probe','orre_runtime_extra',False),('thread_probe','orre_thread_extra',False),
                ('os_threads_probe','orre_threads_extra',False),('idle_probe','orre_idle_extra',False),('video_probe','orre_video_extra',False),('gx_copy_probe','orre_gx_extra',False),('gx_geometry_probe','orre_geometry_extra',False)]
        for unit,registry_name,variadic in probes:
            obj,registry,_=build_probe(clang,port,output/unit,'arm64-apple-macos11.0',native,native/'probes'/f'{unit}.c',unit,variadic,registry_name)
            inputs += [obj,registry]
        assembly=output/'stack.o';run([clang,'--no-default-config','--target=arm64-apple-macos11.0','-c',native/'core/guest_stack_arm64.S','-o',assembly])
        inputs += [assembly,library]
        inputs += [native/'core'/f'{n}.c' for n in ['guest_window','guest_access','guest_stack','extra_image','game_subset','disc_header','runtime_core','host_clock','dvd_services','function_dispatch','thread_stack','native_thread','os_context','os_threads','os_alarm','video','xfb','gx_copy','gx_geometry']]
        inputs += [native/'tests'/f'{n}.c' for n in ['extra_image_runner','guest_stack_runner','runtime_services_runner','thread_stacks_runner','os_threads_runner','alarms_runner','idle_runner','video_runner','gx_copy_runner','gx_geometry_runner','full_probe_runner']]
        defines=['ORRE_FULL_TEST_STANDALONE','ORRE_CONVERTED_RUNTIME_PROBE','ORRE_CONVERTED_THREAD_PROBE','ORRE_CONVERTED_OS_THREADS_PROBE','ORRE_CONVERTED_IDLE_PROBE','ORRE_CONVERTED_VIDEO_PROBE','ORRE_CONVERTED_GX_COPY_PROBE','ORRE_CONVERTED_GX_GEOMETRY_PROBE']
        exe=output/'run';run([cc,*flags,'-std=c11','-O2','-Wall','-Wextra','-Werror',*['-D'+d for d in defines],'-I'+str(native/'core'),*inputs,'-o',exe])
        print(run([exe,disc]).strip())


if __name__=='__main__':
    p=argparse.ArgumentParser(description=__doc__)
    for n in ['port','subset','library']:p.add_argument('--'+n,required=True)
    a=p.parse_args();check(a.port,a.subset,a.library)
