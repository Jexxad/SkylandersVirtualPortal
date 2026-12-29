package com.vvisions.Ignition;

import android.app.Activity;
import android.content.Intent;
import android.content.res.AssetFileDescriptor;
import android.os.Bundle;
import android.os.Environment;
import android.view.Gravity;
import android.widget.TextView;
import java.io.File;
import java.io.FileOutputStream;
import java.io.InputStream;

/**
 * The launcher of the one-APK build. The first time, it copies the game's data (assets/main.obb,
 * stored uncompressed in this APK) to where the game reads it, Android/obb/PKG/main.VERSION.PKG.obb,
 * then starts the game. Its name has the length of the downloader activity it replaces in the manifest.
 */
public class IgnitionDataUnpackActivity extends Activity {
    private TextView text;

    @Override
    protected void onCreate(Bundle state) {
        super.onCreate(state);
        try {
            final AssetFileDescriptor data = getAssets().openFd("main.obb");
            int version = getPackageManager().getPackageInfo(getPackageName(), 0).versionCode;
            // the same path as the game's Helpers.generateSaveFileName and its native "%s/Android/obb/%s"
            final File dir = new File(Environment.getExternalStorageDirectory(), "Android/obb/" + getPackageName());
            final File obb = new File(dir, "main." + version + "." + getPackageName() + ".obb");
            if (obb.length() == data.getLength()) {
                data.close();
                startGame();
                return;
            }
            getObbDir();   // makes the folder, owned by the game
            text = new TextView(this);
            text.setGravity(Gravity.CENTER);
            text.setTextSize(22);
            text.setPadding(64, 64, 64, 64);
            text.setText("Setting up the game\n(first launch only, about a minute)");
            setContentView(text);
            new Thread(new Runnable() {
                public void run() { copy(data, dir, obb); }
            }).start();
        } catch (Exception e) {
            fail(e);
        }
    }

    private void copy(AssetFileDescriptor data, File dir, File obb) {
        try {
            dir.mkdirs();
            File part = new File(dir, obb.getName() + ".part");
            long total = data.getLength(), done = 0;
            int shown = -1;
            byte[] buf = new byte[1 << 20];
            InputStream in = data.createInputStream();
            FileOutputStream out = new FileOutputStream(part);
            try {
                while (done < total) {
                    int n = in.read(buf, 0, (int) Math.min(buf.length, total - done));
                    if (n < 0) throw new java.io.EOFException("the game data in the APK ends early");
                    out.write(buf, 0, n);
                    done += n;
                    final int pct = (int) (done * 100 / total);
                    if (pct != shown) {
                        shown = pct;
                        runOnUiThread(new Runnable() {
                            public void run() { text.setText("Setting up the game\n" + pct + "%"); }
                        });
                    }
                }
                out.getFD().sync();
            } finally {
                out.close();
                in.close();
            }
            obb.delete();
            if (!part.renameTo(obb)) throw new java.io.IOException("could not rename " + part);
            runOnUiThread(new Runnable() {
                public void run() { startGame(); }
            });
        } catch (final Exception e) {
            runOnUiThread(new Runnable() {
                public void run() { fail(e); }
            });
        }
    }

    private void startGame() {
        Intent i = new Intent(this, IgnitionNativeActivity.class);
        i.setFlags(Intent.FLAG_ACTIVITY_NEW_TASK | Intent.FLAG_ACTIVITY_CLEAR_TASK);
        startActivity(i);
        overridePendingTransition(0, 0);
        finish();
    }

    private void fail(Exception e) {
        TextView t = new TextView(this);
        t.setGravity(Gravity.CENTER);
        t.setTextSize(18);
        t.setPadding(64, 64, 64, 64);
        t.setText("Could not set up the game data.\nThe game needs about 700 MB of free space.\n\n" + e);
        setContentView(t);
    }
}
