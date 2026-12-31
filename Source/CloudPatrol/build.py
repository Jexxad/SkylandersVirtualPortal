"""Make the one-APK, offline, VirtPort-ready Cloud Patrol 1.9.6.

    py -I build.py com.activision.skylanders.cloudpatrol.apk main.39758.com.activision.skylanders.cloudpatrol.obb KEY.jks KEY.txt OUT.apk

  1. builds libPortalController.so (portal.c), the portal library the Android game asks for but never had;
  2. patches the game's C# code (patch.cs);
  3. adds classes2.dex (src/): the game's activity, which also starts the portal and hides the navigation bar;
  4. puts the OBB's files next to the APK's own in assets/bin/Data, and turns off the game's OBB setting;
  5. targets Android 7 (24) instead of 4.0.3 (15): Android 14 and 15 refuse older ones. That needs libraries
     without text relocations, so their code is loaded writable instead (allowed below target 26);
  6. signs it with the Battlegrounds Revival's key (zipalign, then jarsigner), like oneapk/one_apk.py.

Needs Zig 0.13 (on PATH, or ZIG=path, or `pip install ziglang==0.13.0`), pyelftools, the .NET 10 SDK, a JDK
(javac, jarsigner), and the Android SDK (ANDROID_HOME; build-tools and one platform).
"""
import glob, io, os, shutil, struct, subprocess, sys, tempfile, zipfile
from elftools.elf.elffile import ELFFile

HERE = os.path.dirname(os.path.abspath(__file__))
ZIG = [os.environ.get('ZIG') or shutil.which('zig')]
if not ZIG[0]:
    ZIG = [sys.executable, '-m', 'ziglang']
SDK = os.environ.get('ANDROID_HOME') or os.path.join(os.environ.get('LOCALAPPDATA', ''), 'Android', 'Sdk')
ARM = ['-target', 'arm-linux-musleabi', '-mcpu=cortex_a8', '-mfloat-abi=softfp', '-marm', '-g0']
STUBS = {'c': 'socket send recv close usleep __errno pthread_create setsockopt bind listen accept clock_gettime '
              'memcpy memset', 'log': '__android_log_print'}
DATA, LIB = 'assets/bin/Data/', 'lib/armeabi-v7a/'
CODE, SETTINGS = DATA + 'Managed/Assembly-CSharp.dll', DATA + 'settings.xml'
ACTIVITY = [('com.vvisions.bedrock.' + n).encode('utf-16le') for n in ('BedrockUnityPlayerActivity', 'VirtPortCloudPatrolMainAct')]
assert len(ACTIVITY[0]) == len(ACTIVITY[1])
TARGET_SDK = 24


def run(*a, cwd=None):
    r = subprocess.run(a, capture_output=True, text=True, cwd=cwd)
    if r.returncode:
        sys.exit('%s failed:\n%s%s' % (a[0], r.stdout, r.stderr))


def newest(pattern):
    found = glob.glob(os.path.join(SDK, *pattern))
    if not found:
        sys.exit('not found: ' + os.path.join(SDK, *pattern))
    return max(found, key=lambda p: [int(x) if x.isdigit() else 0 for x in p.replace('-', '.').replace(os.sep, '.').split('.')])


def build_portal(tmp):
    for name, funcs in STUBS.items():
        src = os.path.join(tmp, name + '.c')
        with open(src, 'w') as f:
            f.writelines('void %s(void) {}\n' % x for x in funcs.split())
        run(*ZIG, 'cc', *ARM, '-shared', '-nostdlib', '-fno-builtin', '-w', '-s', '-Wl,-soname,lib%s.so' % name,
            '-o', os.path.join(tmp, 'lib%s.so' % name), src)
    out = os.path.join(tmp, 'libPortalController.so')
    run(*ZIG, 'cc', *ARM, '-shared', '-nostdlib', '-fPIC', '-O2', '-s', '-fno-stack-protector', '-fvisibility=hidden',
        '-fno-unwind-tables', '-fno-asynchronous-unwind-tables', '-Wl,-soname,libPortalController.so', '-Wl,--hash-style=both',
        '-I', HERE, '-I', os.path.join(HERE, '..', 'Battlegrounds'),
        '-o', out, os.path.join(HERE, 'portal.c'), os.path.join(tmp, 'libc.so'), os.path.join(tmp, 'liblog.so'))
    with open(out, 'rb') as f:
        data = f.read()
    need = {s.name for s in ELFFile(io.BytesIO(data)).get_section_by_name('.dynsym').iter_symbols()
            if s['st_shndx'] == 'SHN_UNDEF' and s.name}
    assert need <= set(' '.join(STUBS.values()).split()), need
    return data


def build_dex(tmp):
    android = os.path.join(newest(['platforms', 'android-*']), 'android.jar')
    tools = newest(['build-tools', '*'])
    classes = os.path.join(tmp, 'classes')
    run('javac', '--release', '8', '-Xlint:-options', '-cp', android, '-sourcepath', os.path.join(HERE, 'stubs'), '-d', classes,
        *glob.glob(os.path.join(HERE, 'src', '**', '*.java'), recursive=True))
    java = os.path.join(os.path.dirname(os.path.realpath(shutil.which('javac'))), 'java')     # an older java may be first on PATH
    run(java, '-cp', os.path.join(tools, 'lib', 'd8.jar'), 'com.android.tools.r8.D8', '--release', '--min-api', str(TARGET_SDK - 1),
        '--lib', android, '--classpath', classes, '--output', tmp,
        os.path.join(classes, 'com', 'vvisions', 'bedrock', 'VirtPortCloudPatrolMainAct.class'))
    with open(os.path.join(tmp, 'classes.dex'), 'rb') as f:
        return f.read()


def patch_code(data, tmp):
    old, new = os.path.join(tmp, 'Assembly-CSharp.dll'), os.path.join(tmp, 'patched.dll')
    with open(old, 'wb') as f:
        f.write(data)
    run('dotnet', 'run', os.path.join(HERE, 'patch.cs'), '--', old, new, cwd=tmp)
    with open(new, 'rb') as f:
        return f.read()


def drop_textrel(lib):
    """Make the code segment writable and remove DT_TEXTREL, so the relocations inside it still work."""
    elf = ELFFile(io.BytesIO(lib))
    dyn = elf.get_section_by_name('.dynamic')
    tags = [t.entry.d_tag for t in dyn.iter_tags()]
    if 'DT_TEXTREL' not in tags:
        return lib
    out = bytearray(lib)
    at, end = dyn['sh_offset'] + 8 * tags.index('DT_TEXTREL'), dyn['sh_offset'] + 8 * len(tags)
    out[at:end] = lib[at + 8:end] + bytes(8)
    for i, s in enumerate(elf.iter_segments()):
        if s['p_type'] == 'PT_LOAD' and s['p_flags'] & 1:
            struct.pack_into('<I', out, elf['e_phoff'] + i * elf['e_phentsize'] + 24, s['p_flags'] | 2)
    return bytes(out)


def patch_manifest(data):
    assert data.count(ACTIVITY[0]) == 1
    data = data.replace(*ACTIVITY)
    o = 8                                                   # as one_apk.set_min_sdk, for targetSdkVersion (0x01010270)
    while struct.unpack_from('<H', data, o)[0] != 0x0180:
        o += struct.unpack_from('<I', data, o + 4)[0]
    n = struct.unpack_from('<I', data, o + 4)[0]
    idx = struct.unpack_from('<%dI' % ((n - 8) // 4), data, o + 8).index(0x01010270)
    hits = [k for k in range(o + n, len(data) - 20) if struct.unpack_from('<I', data, k + 4)[0] == idx and
            data[k + 12:k + 20] == bytes([8, 0, 0, 0x10, 15, 0, 0, 0])]
    assert len(hits) == 1, hits
    return data[:hits[0] + 16] + struct.pack('<I', TARGET_SDK) + data[hits[0] + 20:]


def main():
    apk, obb, key, key_txt, out = sys.argv[1:6]
    tmpzip = out + '.tmp'
    with tempfile.TemporaryDirectory() as tmp, zipfile.ZipFile(apk) as za, zipfile.ZipFile(obb) as zo, \
            zipfile.ZipFile(tmpzip, 'w') as z:
        settings = za.read(SETTINGS)
        assert settings.count(b'"useObb">True') == 1, 'this is not the Cloud Patrol build the patches were made for'
        new = {CODE: patch_code(za.read(CODE), tmp), SETTINGS: settings.replace(b'"useObb">True', b'"useObb">False'),
               'AndroidManifest.xml': patch_manifest(za.read('AndroidManifest.xml'))}
        new.update({n: drop_textrel(za.read(n)) for n in za.namelist() if n.startswith(LIB)})
        added = {LIB + 'libPortalController.so': build_portal(tmp), 'classes2.dex': build_dex(tmp)}
        seen = set(added)
        for zin in (za, zo):
            for info in zin.infolist():
                if info.is_dir() or info.filename.startswith('META-INF/'):
                    continue
                assert info.filename not in seen, info.filename
                assert zin is za or info.filename.startswith(DATA), info.filename
                seen.add(info.filename)
                zi = zipfile.ZipInfo(info.filename, info.date_time)
                zi.compress_type, zi.external_attr = info.compress_type, info.external_attr
                z.writestr(zi, new.get(info.filename) or zin.read(info))
        for name, data in added.items():
            z.writestr(zipfile.ZipInfo(name), data, zipfile.ZIP_DEFLATED)
    pw = [l.split(':', 1)[1].strip() for l in open(key_txt, encoding='utf-8') if l.startswith('storepass/keypass:')][0]
    subprocess.run(['jarsigner', '-keystore', key, '-storepass', pw, '-keypass', pw, '-digestalg', 'SHA-256',
                    '-sigalg', 'SHA256withRSA', tmpzip, 'bgtest'], check=True, stdout=subprocess.DEVNULL)
    if os.path.exists(out):
        os.remove(out)
    run(os.path.join(newest(['build-tools', '*']), 'zipalign'), '-p', '4', tmpzip, out)     # after a v1 signature, alignment is allowed
    os.remove(tmpzip)
    print('built', out)


if __name__ == '__main__':
    main()
