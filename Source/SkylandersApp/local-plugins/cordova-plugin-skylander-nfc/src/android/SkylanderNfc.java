package com.virtport.skylandernfc;

import android.app.Activity;
import android.content.Intent;
import android.nfc.NfcAdapter;
import android.nfc.Tag;
import android.nfc.TagLostException;
import android.nfc.tech.MifareClassic;
import android.os.Bundle;
import android.provider.Settings;
import android.util.Base64;

import org.apache.cordova.CallbackContext;
import org.apache.cordova.CordovaPlugin;
import org.apache.cordova.PluginResult;
import org.json.JSONArray;
import org.json.JSONException;
import org.json.JSONObject;

import java.io.IOException;
import java.util.Arrays;

/**
 * Reads a physical Skylanders figure (MIFARE Classic 1K) into the same
 * 1024-byte image format used by the app's .dump files.
 *
 * Every sector is protected by a Key A derived from the tag's 4-byte UID
 * (the CRC48 scheme Dolphin and Cemu use when they generate figures).
 * Sector trailers read back with Key A zeroed, so it is written back in
 * afterwards to give a dump identical to the tag's contents.
 */
public class SkylanderNfc extends CordovaPlugin implements NfcAdapter.ReaderCallback {

    private static final int DUMP_SIZE = 1024;
    private static final int SECTORS = 16;
    private static final int BLOCKS_PER_SECTOR = 4;
    private static final int BLOCK_SIZE = 16;

    private CallbackContext scanCallback;
    private boolean readerModeOn = false;

    @Override
    public boolean execute(String action, JSONArray args, CallbackContext cb) throws JSONException {
        switch (action) {
            case "getStatus":
                cb.success(status());
                return true;
            case "startScan":
                startScan(cb);
                return true;
            case "stopScan":
                stopScan();
                cb.success();
                return true;
            case "openSettings":
                cordova.getActivity().startActivity(new Intent(Settings.ACTION_NFC_SETTINGS));
                cb.success();
                return true;
            default:
                return false;
        }
    }

    private JSONObject status() throws JSONException {
        NfcAdapter adapter = NfcAdapter.getDefaultAdapter(cordova.getActivity());
        JSONObject o = new JSONObject();
        o.put("supported", adapter != null);
        o.put("enabled", adapter != null && adapter.isEnabled());
        o.put("mifareClassic", hasMifareClassicSupport());
        return o;
    }

    /** MIFARE Classic needs an NXP NFC controller; many non-Samsung phones lack one. */
    private boolean hasMifareClassicSupport() {
        return cordova.getActivity().getPackageManager().hasSystemFeature("com.nxp.mifare");
    }

    private void startScan(CallbackContext cb) {
        Activity activity = cordova.getActivity();
        NfcAdapter adapter = NfcAdapter.getDefaultAdapter(activity);
        if (adapter == null) {
            fail(cb, "NO_NFC", "This device has no NFC reader.");
            return;
        }
        if (!adapter.isEnabled()) {
            fail(cb, "NFC_DISABLED", "NFC is turned off. Turn it on in Android settings.");
            return;
        }
        CallbackContext previous;
        synchronized (this) {
            previous = scanCallback;
            scanCallback = cb;
        }
        if (previous != null && previous != cb) {
            fail(previous, "CANCELLED", "Scan replaced by a new request.");
        }
        enableReaderMode();
    }

    private void enableReaderMode() {
        Activity activity = cordova.getActivity();
        activity.runOnUiThread(() -> {
            NfcAdapter adapter = NfcAdapter.getDefaultAdapter(activity);
            if (adapter == null) return;
            Bundle opts = new Bundle();
            opts.putInt(NfcAdapter.EXTRA_READER_PRESENCE_CHECK_DELAY, 500);
            adapter.enableReaderMode(activity, this,
                    NfcAdapter.FLAG_READER_NFC_A | NfcAdapter.FLAG_READER_SKIP_NDEF_CHECK, opts);
            readerModeOn = true;
        });
    }

    private void disableReaderMode() {
        Activity activity = cordova.getActivity();
        activity.runOnUiThread(() -> {
            if (!readerModeOn) return;
            NfcAdapter adapter = NfcAdapter.getDefaultAdapter(activity);
            if (adapter != null) adapter.disableReaderMode(activity);
            readerModeOn = false;
        });
    }

    private void stopScan() {
        CallbackContext pending;
        synchronized (this) {
            pending = scanCallback;
            scanCallback = null;
        }
        if (pending != null) fail(pending, "CANCELLED", "Scan cancelled.");
        disableReaderMode();
    }

    // Reader mode only works while the activity is in the foreground.
    @Override
    public void onPause(boolean multitasking) {
        disableReaderMode();
    }

    @Override
    public void onResume(boolean multitasking) {
        boolean pending;
        synchronized (this) { pending = scanCallback != null; }
        if (pending) enableReaderMode();
    }

    @Override
    public void onDestroy() {
        stopScan();
    }

    /** Called on a binder thread when a tag enters the field. */
    @Override
    public void onTagDiscovered(Tag tag) {
        CallbackContext cb;
        synchronized (this) { cb = scanCallback; }
        if (cb == null) return;

        try {
            JSONObject result = readFigure(tag);
            synchronized (this) {
                if (scanCallback != cb) return; // cancelled while reading
                scanCallback = null;
            }
            disableReaderMode();
            cb.success(result);
        } catch (ScanError e) {
            if (e.retryable) {
                // Keep listening; just tell the UI what went wrong.
                sendRetry(cb, e);
            } else {
                synchronized (this) {
                    if (scanCallback == cb) scanCallback = null;
                }
                disableReaderMode();
                fail(cb, e.code, e.getMessage());
            }
        }
    }

    private JSONObject readFigure(Tag tag) throws ScanError {
        byte[] uid = tag.getId();
        MifareClassic mfc = null;
        try {
            mfc = MifareClassic.get(tag);
        } catch (RuntimeException ignored) {
            // Some non-NXP stacks throw here instead of returning null.
        }

        if (mfc == null) {
            if (!hasMifareClassicSupport()
                    && Arrays.asList(tag.getTechList()).contains("android.nfc.tech.NfcA")) {
                throw new ScanError("MIFARE_UNSUPPORTED",
                        "Your phone's NFC chip can't read MIFARE Classic tags, which Skylanders figures use.",
                        false);
            }
            throw new ScanError("NOT_A_SKYLANDER", "That tag isn't a Skylanders figure.", true);
        }
        if (uid == null || uid.length < 4 || mfc.getSize() != MifareClassic.SIZE_1K) {
            throw new ScanError("NOT_A_SKYLANDER", "That tag isn't a Skylanders figure.", true);
        }

        byte[] dump = new byte[DUMP_SIZE];
        try {
            mfc.connect();
            mfc.setTimeout(1000);
            for (int sector = 0; sector < SECTORS; sector++) {
                byte[] key = keyA(sector, uid);
                if (!mfc.authenticateSectorWithKeyA(sector, key)) {
                    throw new ScanError("AUTH_FAILED",
                            "Couldn't unlock sector " + sector
                                    + ". This doesn't look like a genuine Skylanders figure.", true);
                }
                int first = mfc.sectorToBlock(sector);
                for (int b = 0; b < BLOCKS_PER_SECTOR; b++) {
                    byte[] block = mfc.readBlock(first + b);
                    System.arraycopy(block, 0, dump, (first + b) * BLOCK_SIZE, BLOCK_SIZE);
                }
                // Key A is never readable; put it back so the dump matches the tag.
                System.arraycopy(key, 0, dump, (first + 3) * BLOCK_SIZE, 6);
            }
        } catch (TagLostException e) {
            throw new ScanError("TAG_LOST",
                    "The figure moved away too soon. Hold it still against the phone.", true);
        } catch (IOException e) {
            throw new ScanError("READ_FAILED", "Read error (" + e.getMessage() + "). Try again.", true);
        } finally {
            try { mfc.close(); } catch (IOException ignored) { }
        }

        try {
            JSONObject o = new JSONObject();
            o.put("uid", toHex(Arrays.copyOf(uid, 4)));
            o.put("data", Base64.encodeToString(dump, Base64.NO_WRAP));
            return o;
        } catch (JSONException e) {
            throw new ScanError("READ_FAILED", e.getMessage(), false);
        }
    }

    // ---- Key derivation ----------------------------------------------------

    /** Sector Key A as the 6 bytes used to authenticate / stored in the trailer. */
    static byte[] keyA(int sector, byte[] uid) {
        byte[] out = new byte[6];
        if (sector == 0) {
            long k = 73L * 2017L * 560381651L; // 4B0B20107CCB
            for (int i = 0; i < 6; i++) out[i] = (byte) (k >>> ((5 - i) * 8));
            return out;
        }
        long crc = crc48(new byte[]{uid[0], uid[1], uid[2], uid[3], (byte) sector});
        for (int i = 0; i < 6; i++) out[i] = (byte) (crc >>> (i * 8));
        return out;
    }

    static long crc48(byte[] data) {
        final long poly = 0x42f0e1eba9ea3693L;
        long crc = 2L * 2L * 3L * 1103L * 12868356821L;
        for (byte d : data) {
            crc ^= ((long) (d & 0xFF)) << 40;
            for (int j = 0; j < 8; j++) {
                if (((crc >>> 47) & 1L) != 0) crc = (crc << 1) ^ poly;
                else crc <<= 1;
            }
        }
        return crc & 0x0000FFFFFFFFFFFFL;
    }

    // ---- Helpers -------------------------------------------------------------

    private static String toHex(byte[] b) {
        StringBuilder sb = new StringBuilder();
        for (byte x : b) sb.append(String.format("%02X", x));
        return sb.toString();
    }

    private static void sendRetry(CallbackContext cb, ScanError e) {
        try {
            JSONObject o = new JSONObject();
            o.put("retry", true);
            o.put("code", e.code);
            o.put("message", e.getMessage());
            PluginResult r = new PluginResult(PluginResult.Status.OK, o);
            r.setKeepCallback(true);
            cb.sendPluginResult(r);
        } catch (JSONException ignored) { }
    }

    private static void fail(CallbackContext cb, String code, String message) {
        try {
            JSONObject o = new JSONObject();
            o.put("code", code);
            o.put("message", message);
            cb.error(o);
        } catch (JSONException e) {
            cb.error(message);
        }
    }

    private static class ScanError extends Exception {
        final String code;
        final boolean retryable;

        ScanError(String code, String message, boolean retryable) {
            super(message);
            this.code = code;
            this.retryable = retryable;
        }
    }
}
