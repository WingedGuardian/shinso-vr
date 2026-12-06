"""Build bundled native sources with MSVC/CMake. No game, save or network operations."""
from pathlib import Path
import argparse,subprocess,shutil
S=Path(__file__).resolve().parent
p=argparse.ArgumentParser(description=__doc__)
p.add_argument('--cmake',default='cmake');p.add_argument('--jobs',type=int,default=4)
p.add_argument('--from-step',choices=['dependencies','sdk','plugin'],default='dependencies')
a=p.parse_args();assert 1<=a.jobs<=8
C=Path(shutil.which(a.cmake) or a.cmake);T=C.with_name('ctest.exe' if C.suffix=='.exe' else 'ctest')
D=S/'build-deps';prefix=D/'install';prefix.mkdir(parents=True,exist_ok=True)
def run(args):
    print(' '.join(str(x) for x in args),flush=True)
    subprocess.run([str(x) for x in args],cwd=S,check=True)
def config(src,dest,*flags):
    run([C,'-S',src,'-B',dest,'-G','Visual Studio 17 2022','-A','x64',
        '-DCMAKE_MSVC_RUNTIME_LIBRARY=MultiThreadedDLL','-DCMAKE_INSTALL_PREFIX='+str(prefix),
        '-DCMAKE_PREFIX_PATH='+str(prefix),*flags])
def build(dest,*targets):run([C,'--build',dest,'--config','Release','--parallel',a.jobs,*(['--target',*targets] if targets else [])])
if a.from_step=='dependencies':
    for name,flags in [
        ('fmt',['-DFMT_TEST=OFF','-DFMT_DOC=OFF','-DFMT_INSTALL=ON']),
        ('spdlog',['-DSPDLOG_FMT_EXTERNAL=ON','-DSPDLOG_BUILD_TESTS=OFF','-DSPDLOG_BUILD_EXAMPLE=OFF','-DSPDLOG_INSTALL=ON']),
        ('directxmath',[]),
        ('directxtk',['-DBUILD_TOOLS=OFF','-DBUILD_XINPUT=ON','-DBUILD_XAUDIO_WIN8=OFF','-DBUILD_TESTING=OFF']),
    ]:
        target=D/name;config(S/'vendor'/name,target,*flags);build(target,'INSTALL')
    shutil.copy2(S/'vendor/rapidcsv/src/rapidcsv.h',prefix/'include/rapidcsv.h')
if a.from_step in ['dependencies','sdk']:
    config(S/'vendor/CommonLibSSE-NG',D/'sdk','-DENABLE_SKYRIM_SE=OFF','-DENABLE_SKYRIM_AE=OFF',
           '-DENABLE_SKYRIM_VR=ON','-DBUILD_TESTS=OFF','-DSKSE_SUPPORT_PATCH_SAFETY=OFF',
           '-DSKSE_SUPPORT_XBYAK=OFF','-DREX_OPTION_INI=OFF','-DREX_OPTION_JSON=OFF','-DREX_OPTION_TOML=OFF',
           '-DRAPIDCSV_INCLUDE_DIRS='+str(prefix/'include'),'-DCMAKE_CXX_FLAGS=/MP'+str(a.jobs))
    build(D/'sdk','CommonLibSSE')
config(S,S/'build','-DSDK_LIBRARY='+str(D/'sdk/Release/CommonLibSSE.lib'))
build(S/'build')
run([T,'--test-dir',S/'build','-C','Release','--output-on-failure'])
print('Source build and offline contracts complete. DLL is in build/Release; nothing installed.')
