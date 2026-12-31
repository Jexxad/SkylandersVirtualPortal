"""Put the VirtPort Wi-Fi portal into the offline Lost Islands 2.0.2 APK.

    py -I build.py SkylandersLostIslands-2.0.2-offline.apk KEY.jks KEY.txt OUT.apk

  1. finds every game function it needs by its exported name, and builds bridge.c against them;
  2. patches lib/armeabi-v7a/libLostIslands.so: the empty portal functions and the achievement
     calls go to the bridge, and the game is told that this device supports a portal;
  3. turns the manifest's old storage permission (unused since Android 4.4) into INTERNET, which
     this offline build does not have and the Wi-Fi portal needs;
  4. leaves out the x86 libraries, so every device runs the patched ARM ones;
  5. gives the Skylander select screen its portal back: the offline build blanked that script out,
     as no Android device had a portal;
  6. signs it with the Battlegrounds Revival's key (zipalign, then jarsigner), like oneapk/one_apk.py.

Needs Zig 0.13 (on PATH, or ZIG=path, or `pip install ziglang==0.13.0`), pyelftools, the JDK's
jarsigner and the Android build-tools' zipalign on PATH.
"""
import hashlib, io, os, shutil, struct, subprocess, sys, tempfile, zipfile, zlib
from elftools.elf.elffile import ELFFile

HERE = os.path.dirname(os.path.abspath(__file__))
ZIG = [os.environ.get('ZIG') or shutil.which('zig')]
if not ZIG[0]:
    ZIG = [sys.executable, '-m', 'ziglang']
GAME = 'lib/armeabi-v7a/libLostIslands.so'
BRIDGE = 'lib/armeabi-v7a/libportalbridge.so'
ARM = ['-target', 'arm-linux-musleabi', '-mcpu=cortex_a8', '-mfloat-abi=softfp', '-marm', '-g0']

DRV = '_ZN18tfbPortalDriver_V2'
OFFSETS = {
    'O_DRV_CTOR': DRV + 'C1Ev', 'O_DRV_MEMSIZE': DRV + '21getMemorySizeRequiredEj', 'O_DRV_SETMEM': DRV + '9setMemoryEPvj',
    'O_DRV_CONNECTED': DRV + '9connectedEi', 'O_DRV_UPDATE': DRV + '6updateEf', 'O_DRV_REPORTOUT': DRV + '9reportOutEPvj',
    'O_DRV_REPORTIN': DRV + '8reportInEPKvj', 'O_DRV_GETTAG': DRV + '6getTagEj',
    'O_DRV_CONNSTATE': '_ZNK18tfbPortalDriver_V218getConnectionStateEv',
    'O_SPYRO_CTOR': '_ZN11tfbSpyroTagC1Ev', 'O_TU_ACTIVATE': '_ZN10TagUpdater8activateEP10tfbRfidTag',
    'O_TU_UPDATE': '_ZN10TagUpdater6updateEv',
    'O_GC_INSTANCE': '_ZN4Core12igTSingletonI10GameCenterE11getInstanceEv',
    'O_GC_LOADED_OK': '_ZN10GameCenter25onLoadAchievementsSuccessEv',
    'O_ACH_INSTANTIATE': '_ZN21GameCenterAchievement19instantiateFromPoolEPN4Core12igMemoryPoolE',
    'O_GET_POOL': '_ZN4Core15igGetMemoryPoolEi', 'O_POOL_ID': 'kMemoryPoolPersistent',
    'O_STRREF_ASSIGN': '_ZN4Core11igStringRefaSEPKc',
}
SUBMIT = '_ZN10GameCenter17submitAchievementEPKcfb'
HOOKS = ['_Z16portalInitializev', '_Z12portalUpdatef', '_Z15portalGetDriverv', '_Z19portalGetTagUpdateri',
         '_Z17portalIsConnectedv', '_ZN10GameCenter23findAchievementInternalEPKc', SUBMIT]     # order = pb_dispatch's numbers
STUBS = {'c': 'socket send recv close usleep __errno calloc pthread_create setsockopt open read write rename '
              'bind listen accept clock_gettime memcpy memset', 'log': '__android_log_print'}


def u32(x): return struct.pack('<I', x & 0xffffffff)


def branch(at, to, link=False):
    d = to - (at + 8)
    assert d % 4 == 0 and -(1 << 25) <= d < (1 << 25)
    return u32((0xeb000000 if link else 0xea000000) | (d >> 2) & 0xffffff)


BX_LR = u32(0xe12fff1e)
def mov_r0(v): return u32(0xe3a00000 | v)


def run(*a):
    r = subprocess.run(a, capture_output=True, text=True)
    if r.returncode:
        sys.exit(r.stdout + r.stderr)


def patch_game(lib, tmp):
    """returns (patched libLostIslands.so, libportalbridge.so)"""
    elf = ELFFile(io.BytesIO(lib))
    syms = {s.name: s['st_value'] for s in elf.get_section_by_name('.dynsym').iter_symbols() if s['st_shndx'] != 'SHN_UNDEF'}
    size = {s.name: s['st_size'] for s in elf.get_section_by_name('.dynsym').iter_symbols()}
    names = elf.get_section_by_name('.dynsym')
    got = {names.get_symbol(r['r_info_sym']).name: r['r_offset'] for r in elf.get_section_by_name('.rel.plt').iter_relocations()}
    loads = [s for s in elf.iter_segments() if s['p_type'] == 'PT_LOAD']
    code, data = loads
    assert code['p_offset'] == code['p_vaddr'] == 0 and lib[0x54:0x58] == u32(1)     # program header 1 is the code
    cave = (code['p_filesz'] + 15) & ~15
    slot = (data['p_vaddr'] + data['p_memsz'] + 15) & ~15        # the rest of .bss's last page is zeroed memory
    assert slot + 4 <= (data['p_vaddr'] + data['p_memsz'] + 0xfff) & ~0xfff

    with open(os.path.join(tmp, 'offsets.h'), 'w') as f:
        f.writelines('#define %s %#x\n' % (k, syms[v]) for k, v in OFFSETS.items())
    for name, funcs in STUBS.items():
        src = os.path.join(tmp, name + '.c')
        with open(src, 'w') as f:
            f.writelines('void %s(void) {}\n' % x for x in funcs.split())
        run(*ZIG, 'cc', *ARM, '-shared', '-nostdlib', '-fno-builtin', '-w', '-s', '-Wl,-soname,lib%s.so' % name,
            '-o', os.path.join(tmp, 'lib%s.so' % name), src)
    bridge = os.path.join(tmp, 'libportalbridge.so')
    run(*ZIG, 'cc', *ARM, '-shared', '-nostdlib', '-fPIC', '-O2', '-s', '-fno-stack-protector', '-fvisibility=hidden',
        '-fno-unwind-tables', '-fno-asynchronous-unwind-tables', '-Wl,-soname,libportalbridge.so', '-Wl,--hash-style=both',
        '-I', tmp, '-I', HERE, '-I', os.path.join(HERE, '..', 'Battlegrounds'),
        '-o', bridge, os.path.join(HERE, 'bridge.c'), os.path.join(tmp, 'libc.so'), os.path.join(tmp, 'liblog.so'))
    with open(bridge, 'rb') as f:
        need = {s.name for s in ELFFile(f).get_section_by_name('.dynsym').iter_symbols() if s['st_shndx'] == 'SHN_UNDEF' and s.name}
    assert need <= set(' '.join(STUBS.values()).split()), need
    obj = os.path.join(tmp, 'loader.o')
    run(*ZIG, 'cc', *ARM, '-c', '-o', obj, os.path.join(HERE, 'loader.S'), '-DCAVE=%#x' % cave, '-DSLOT=%#x' % slot,
        '-DGOT_DLOPEN=%#x' % got['dlopen'], '-DGOT_DLSYM=%#x' % got['dlsym'])
    with open(obj, 'rb') as f:
        e = ELFFile(f)
        text = e.get_section_by_name('.text').data()
        assert not e.get_section_by_name('.rel.text')
    assert cave + len(text) <= data['p_offset'], 'the loader does not fit in the padding'

    out = bytearray(lib)

    def put(at, new, old=None):
        assert old is None or lib[at:at + len(old)] == old, 'this is not the Lost Islands build the patches were made for'
        out[at:at + len(new)] = new

    put(cave, text, bytes(len(text)))
    put(0x64, u32(cave + len(text)) * 2)                 # the code segment's file and memory size
    tramps = syms[SUBMIT] + 4                            # the body of submitAchievement is not used any more
    assert 4 + 8 * len(HOOKS) <= size[SUBMIT]
    for i, name in enumerate(HOOKS):
        put(tramps + 8 * i, u32(0xe3a0c000 | i) + branch(tramps + 8 * i + 4, cave))      # mov ip, #i; b start
        put(syms[name], branch(syms[name], tramps + 8 * i))
    put(syms['_ZN16PortalController21get_SupportedByDeviceEv'], mov_r0(1), mov_r0(0))
    put(syms['_ZN10GameCenter15isAuthenticatedEv'], mov_r0(1) + BX_LR)
    # The scripts turn the portal on once the save and the islands are loaded. Before that they would count no
    # locked islands and award Explorer on the title screen, so achievements wait for the same moment.
    avail = syms['_ZN10GameCenter11isAvailableEv']
    put(avail, branch(avail, syms['_ZN16PortalController11get_EnabledEv']))
    for name in ('authenticateLocalUser', 'logoutLocalUser', 'showAchievements', 'loadAchievements'):       # no Google Play
        put(syms['_ZN10GameCenter%d%sEv' % (len(name), name)], BX_LR)
    A = syms['_ZN10GameCenter32getAchievementIdentifierFromNameEPKc']      # returns the achievement's own name
    put(A, u32(0xe92d4010) + u32(0xe1a04000) + u32(0xe3a03000) + u32(0xe5803000) +        # push {r4,lr}; mov r4,r0; r3=0; *r0=0
        branch(A + 16, syms[OFFSETS['O_STRREF_ASSIGN']], True) + u32(0xe1a00004) + u32(0xe8bd8010))     # r0 = name; mov r0,r4; pop
    with open(bridge, 'rb') as f:
        return bytes(out), f.read()


def patch_manifest(data):
    old, new = 'android.permission.WRITE_EXTERNAL_STORAGE', 'android.permission.INTERNET'
    a, b = (struct.pack('<H', len(s)) + s.encode('utf-16le') + b'\0\0' for s in (old, new))
    assert data.count(a) == 1
    data = data.replace(a, b + bytes(len(a) - len(b)))
    o = 8                                                # its maxSdkVersion (0x01010271) of 18 has to go too
    while struct.unpack_from('<H', data, o)[0] != 0x0180:
        o += struct.unpack_from('<I', data, o + 4)[0]
    n = struct.unpack_from('<I', data, o + 4)[0]
    idx = struct.unpack_from('<%dI' % ((n - 8) // 4), data, o + 8).index(0x01010271)
    hits = [k for k in range(o + n, len(data) - 20) if struct.unpack_from('<I', data, k + 4)[0] == idx and
            data[k + 12:k + 16] == bytes([8, 0, 0, 0x10])]
    assert len(hits) == 1, hits
    return data[:hits[0] + 16] + u32(10000) + data[hits[0] + 20:]


OBB = 'assets/main.2551671.com.activision.skylanders.lostislands.obb'
OBB_BLOCK = 0x14a500, 12864         # the packed 32 KB of Scripts.vvl with SkylanderSelectPortal*, and its room


def patch_scripts(block):
    """OBB_BLOCK's bytes -> the same with the portal's scripts restored, repacked in the same room"""
    n = struct.unpack_from('<H', block)[0]
    code = bytearray(zlib.decompress(block[2:2 + n], -15))
    for at, old, new in (
            # SkylanderSelectPortalAnimator.onInitialize drew the portal from its unlock level on; it was made to never do so
            (0x11b, '0a002b36', '0a062d36'),
            # ...and don't draw the button beside it: it asks for a figure's web code, which only the dead server could check
            (0x141, '02027b210f0000027b240f000028db080000', '00' * 18),
            # SkylanderSelectPortalLauncher.onClick, run when a figure is on the portal: keep the portal session,
            # play the click, close this menu, open the menu "Portal" (the calls are those of PortalMenuOpen.onClick)
            (0x2c5, '2a' + '00' * 48, '001780320100' + '00729e1d0000282d010000262857000000026ff50800000028e0100000725add0000'
                                      '14176fe8100000002a')):
        old, new = bytes.fromhex(old), bytes.fromhex(new)
        assert len(old) == len(new) and code[at:at + len(old)] == old, 'this is not the offline build the patches were made for'
        code[at:at + len(new)] = new
    z = zlib.compressobj(9, 8, -15, 9)
    out = z.compress(bytes(code)) + z.flush()
    assert len(out) + 2 <= len(block), 'the scripts do not fit'
    return (struct.pack('<H', len(out)) + out).ljust(len(block), b'\0')


def obb_chunks(z):
    """the patched OBB in pieces, cut so that OBB_BLOCK is one of them"""
    at, room = OBB_BLOCK
    with z.open(OBB) as r:
        yield r.read(at)
        yield patch_scripts(r.read(room))
        while chunk := r.read(1 << 20):
            yield chunk


def main():
    src, key, key_txt, out = sys.argv[1:5]
    tmpzip = out + '.tmp'
    with tempfile.TemporaryDirectory() as tmp, zipfile.ZipFile(src) as zin, zipfile.ZipFile(tmpzip, 'w') as z:
        game, bridge = patch_game(zin.read(GAME), tmp)
        obb_id = hashlib.sha256()
        for chunk in obb_chunks(zin):
            obb_id.update(chunk)
        for info in zin.infolist():
            if info.filename.startswith(('META-INF/', 'lib/x86/')):
                continue
            zi = zipfile.ZipInfo(info.filename, info.date_time)
            zi.compress_type, zi.external_attr = info.compress_type, info.external_attr
            if info.filename == GAME:
                z.writestr(zi, game)
            elif info.filename == 'AndroidManifest.xml':
                z.writestr(zi, patch_manifest(zin.read(info)))
            elif info.filename == 'assets/obb.id':       # the app unpacks its OBB again when this changes
                z.writestr(zi, obb_id.hexdigest()[:info.file_size])
            elif info.filename == OBB:
                zi.file_size = info.file_size
                with z.open(zi, 'w') as w:
                    w.writelines(obb_chunks(zin))
            else:
                zi.file_size = info.file_size
                with zin.open(info) as r, z.open(zi, 'w') as w:
                    shutil.copyfileobj(r, w, 1 << 20)
        z.writestr(zipfile.ZipInfo(BRIDGE), bridge, zipfile.ZIP_DEFLATED)
    pw = [l.split(':', 1)[1].strip() for l in open(key_txt, encoding='utf-8') if l.startswith('storepass/keypass:')][0]
    subprocess.run(['jarsigner', '-keystore', key, '-storepass', pw, '-keypass', pw, '-digestalg', 'SHA-256',
                    '-sigalg', 'SHA256withRSA', tmpzip, 'bgtest'], check=True, stdout=subprocess.DEVNULL)
    if os.path.exists(out):
        os.remove(out)
    subprocess.run(['zipalign', '-p', '4', tmpzip, out], check=True)     # after a v1 signature, alignment is allowed
    os.remove(tmpzip)
    print('built', out)


if __name__ == '__main__':
    main()
