"""Make the one-APK tablet build: the game and its data in one file, installable with a tap.

    py -I one_apk.py Battlegrounds-phone.apk main.29.com.activision.skylanders.battlegrounds.obb KEY.jks KEY.txt OUT.apk

From the Revival's phone build it:
  1. adds the game data as assets/main.obb, stored (not compressed) so the app can copy it as is;
  2. adds classes2.dex, the first-launch setup screen (src/, built with javac --release 8 and d8 --min-api 23),
     and makes it the launcher in place of the downloader activity (same length name, so the manifest keeps its layout);
  3. raises minSdkVersion, which is also the target (the manifest has none), from 17 to 23: Android 14 and later
     refuse to install anything that targets below 23;
  4. signs it with the Revival's key (zipalign, then jarsigner as build.py does).
"""
import os, struct, subprocess, sys, zipfile

HERE = os.path.dirname(os.path.abspath(__file__))
OLD = 'com.vvisions.Ignition.IgnitionDownloaderActivity'.encode('utf-16le')
NEW = 'com.vvisions.Ignition.IgnitionDataUnpackActivity'.encode('utf-16le')
assert len(OLD) == len(NEW)
SDK = 23


def set_min_sdk(data, value):        # as rename_pkg.set_target_sdk: the int attribute named minSdkVersion (0x0101020c)
    o = 8
    while True:
        typ, hsz, sz = struct.unpack_from('<HHI', data, o)
        if typ == 0x0180:
            idx = struct.unpack_from('<%dI' % ((sz - 8) // 4), data, o + 8).index(0x0101020c)
            break
        o += sz
    hits = [k for k in range(len(data) - 20)
            if struct.unpack_from('<I', data, k + 4)[0] == idx and data[k + 12:k + 16] == bytes([8, 0, 0, 0x10])]
    assert len(hits) == 1, hits
    k = hits[0]
    print('minSdkVersion %d -> %d' % (struct.unpack_from('<I', data, k + 16)[0], value))
    return data[:k + 16] + struct.pack('<I', value) + data[k + 20:]


def main():
    src, obb, key, key_txt, out = sys.argv[1:6]
    tmp = out + '.tmp'
    zin = zipfile.ZipFile(src)
    with zipfile.ZipFile(tmp, 'w') as z:
        for info in zin.infolist():
            if info.filename.startswith('META-INF/'):
                continue
            data = zin.read(info)
            if info.filename == 'AndroidManifest.xml':
                assert data.count(OLD) == 1, data.count(OLD)
                data = set_min_sdk(data.replace(OLD, NEW), SDK)
            zi = zipfile.ZipInfo(info.filename, info.date_time)
            zi.compress_type, zi.external_attr = info.compress_type, info.external_attr
            z.writestr(zi, data)
        z.write(os.path.join(HERE, 'classes2.dex'), 'classes2.dex', zipfile.ZIP_DEFLATED)
        print('adding the game data (%d MB)' % (os.path.getsize(obb) >> 20))
        z.write(obb, 'assets/main.obb', zipfile.ZIP_STORED)
    pw = [l.split(':', 1)[1].strip() for l in open(key_txt, encoding='utf-8') if l.startswith('storepass/keypass:')][0]
    subprocess.run(['jarsigner', '-keystore', key, '-storepass', pw, '-keypass', pw, '-digestalg', 'SHA-256',
                    '-sigalg', 'SHA256withRSA', tmp, 'bgtest'], check=True, stdout=subprocess.DEVNULL)
    if os.path.exists(out):
        os.remove(out)
    subprocess.run(['zipalign', '-p', '4', tmp, out], check=True)   # after a v1 signature, alignment is allowed
    os.remove(tmp)
    print('built', out)


if __name__ == '__main__':
    main()
