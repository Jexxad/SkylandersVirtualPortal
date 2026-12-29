package com.virtport.skylandernfc;

import android.app.Activity;
import android.content.Intent;
import android.nfc.NfcAdapter;
import android.nfc.Tag;
import android.nfc.TagLostException;
import android.nfc.tech.MifareClassic;
import android.nfc.tech.NfcA;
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
import java.util.concurrent.Executors;
import java.util.concurrent.ScheduledExecutorService;
import java.util.concurrent.ScheduledFuture;
import java.util.concurrent.TimeUnit;

/**
 * Reads and writes physical Skylanders figures (MIFARE Classic 1K) using the
 * same 1024-byte image format as the app's .dump files.
 *
 * Every sector is protected by a Key A derived from the tag's 4-byte UID
 * (the CRC48 scheme Dolphin and Cemu use when they generate figures).
 *
 * Two modes:
 *  - Scan: one-shot read for importing a figure.
 *  - Live: behaves like a portal. Emits "placed" when a figure is read,
 *    keeps the connection open and polls it, and emits "removed" when it
 *    leaves the phone. While present, writeFigure() saves progress to it.
 *
 * Cards people write themselves from a .dump (blank "S50" cards flashed with
 * MIFARE Classic Tool) don't always take the dump's UID. Their sectors are then
 * locked with keys made from the original figure's UID, not the card's. For
 * those, the app passes in the block 0 of every dump it ships, and the reader
 * tries the ones with the same character ID until a key fits. The figure is
 * then reported with the original block 0, because the game derives its save
 * encryption keys from it.
 *
 * Writes only touch data blocks in sectors 1-15. Sector 0 (identity) and the
 * sector trailers (keys and access bits, which Skylanders lock anyway) are
 * never written, so an interrupted write can always be redone.
 */
public class SkylanderNfc extends CordovaPlugin implements NfcAdapter.ReaderCallback {

    private static final int DUMP_SIZE = 1024;
    private static final int SECTORS = 16;
    private static final int BLOCKS_PER_SECTOR = 4;
    private static final int BLOCK_SIZE = 16;
    private static final long POLL_MS = 400;
    private static final byte[] DEFAULT_KEY = {
            (byte) 0xFF, (byte) 0xFF, (byte) 0xFF, (byte) 0xFF, (byte) 0xFF, (byte) 0xFF };

    /** "charId:variant" -> block 0 (hex) of each shipped dump with that ID. */
    private volatile JSONObject knownFigures;

    private enum Mode { NONE, SCAN, LIVE }

    private Mode mode = Mode.NONE;
    private CallbackContext scanCallback;
    private CallbackContext liveCallback;
    private boolean readerModeOn = false;

    /** All tag I/O runs on this one thread so polls and writes never overlap. */
    private final ScheduledExecutorService io = Executors.newSingleThreadScheduledExecutor();
    private Present present;          // only touched on the io thread
    private ScheduledFuture<?> pollTask;
    private int pollFailures;         // consecutive failed presence checks

    /** The figure currently on the phone in live mode. */
    private static class Present {
        final MifareClassic mfc;
        final String uidHex;      // the card's real UID
        final byte[] dump;        // what the game sees (original block 0 for remapped copies)
        final byte[][] keys;      // Key A that opened each sector
        final boolean remapped;   // a copied card whose UID didn't match its dump
        Present(MifareClassic mfc, byte[] uid, byte[] dump, byte[][] keys, boolean remapped) {
            this.mfc = mfc;
            this.uidHex = toHex(Arrays.copyOf(uid, 4));
            this.dump = dump;
            this.keys = keys;
            this.remapped = remapped;
        }
    }

    @Override
    public boolean execute(String action, JSONArray args, CallbackContext cb) throws JSONException {
        switch (action) {
            case "getStatus":
                cb.success(status());
                return true;
            case "startScan":
                setKnownFigures(args);
                startScan(cb);
                return true;
            case "stopScan":
                stopScan();
                cb.success();
                return true;
            case "startLive":
                setKnownFigures(args);
                startLive(cb);
                return true;
            case "stopLive":
                stopLive();
                cb.success();
                return true;
            case "writeFigure":
                writeFigure(args.getString(0), args.getString(1), cb);
                return true;
            case "openSettings":
                cordova.getActivity().startActivity(new Intent(Settings.ACTION_NFC_SETTINGS));
                cb.success();
                return true;
            default:
                return false;
        }
    }

    private void setKnownFigures(JSONArray args) {
        JSONObject known = args.optJSONObject(0);
        if (known != null) knownFigures = known;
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

    /** Returns false (and fails cb) if NFC can't be used right now. */
    private boolean checkAdapter(CallbackContext cb) {
        NfcAdapter adapter = NfcAdapter.getDefaultAdapter(cordova.getActivity());
        if (adapter == null) {
            fail(cb, "NO_NFC", "This device has no NFC reader.");
            return false;
        }
        if (!adapter.isEnabled()) {
            fail(cb, "NFC_DISABLED", "NFC is turned off. Turn it on in Android settings.");
            return false;
        }
        return true;
    }

    // ---- Scan mode -------------------------------------------------------------

    private void startScan(CallbackContext cb) {
        if (!checkAdapter(cb)) return;
        stopLive();
        CallbackContext previous;
        synchronized (this) {
            previous = scanCallback;
            scanCallback = cb;
            mode = Mode.SCAN;
        }
        if (previous != null && previous != cb) {
            fail(previous, "CANCELLED", "Scan replaced by a new request.");
        }
        enableReaderMode();
    }

    private void stopScan() {
        CallbackContext pending;
        synchronized (this) {
            pending = scanCallback;
            scanCallback = null;
            if (mode == Mode.SCAN) mode = Mode.NONE;
        }
        if (pending != null) fail(pending, "CANCELLED", "Scan cancelled.");
        if (mode == Mode.NONE) disableReaderMode();
    }

    // ---- Live mode -------------------------------------------------------------

    private void startLive(CallbackContext cb) {
        if (!checkAdapter(cb)) return;
        stopScan();
        CallbackContext previous;
        synchronized (this) {
            previous = liveCallback;
            liveCallback = cb;
            mode = Mode.LIVE;
        }
        if (previous != null && previous != cb) {
            fail(previous, "CANCELLED", "Live portal restarted.");
        }
        enableReaderMode();
        sendLive(event("ready"));
    }

    private void stopLive() {
        CallbackContext pending;
        synchronized (this) {
            pending = liveCallback;
            liveCallback = null;
            if (mode == Mode.LIVE) mode = Mode.NONE;
        }
        io.execute(() -> dropPresent(false));
        if (pending != null) fail(pending, "CANCELLED", "Live portal stopped.");
        if (mode == Mode.NONE) disableReaderMode();
    }

    private void handleLiveTag(Tag tag) {
        if (present != null) dropPresent(true);
        Present p;
        try {
            p = readFigure(tag, true);
        } catch (ScanError e) {
            if (e.retryable) {
                sendLive(retryEvent(e));
            } else {
                CallbackContext cb;
                synchronized (this) {
                    cb = liveCallback;
                    liveCallback = null;
                    mode = Mode.NONE;
                }
                disableReaderMode();
                if (cb != null) fail(cb, e.code, e.getMessage());
            }
            return;
        }
        present = p;
        pollFailures = 0;
        try {
            JSONObject o = event("placed");
            o.put("uid", p.uidHex);
            o.put("data", Base64.encodeToString(p.dump, Base64.NO_WRAP));
            o.put("remapped", p.remapped);
            sendLive(o);
        } catch (JSONException ignored) { }
        pollTask = io.scheduleWithFixedDelay(this::poll, POLL_MS, POLL_MS, TimeUnit.MILLISECONDS);
    }

    /** Cheap presence check: unlock sector 0 and read block 0. */
    private void poll() {
        Present p = present;
        if (p == null) return;
        try {
            if (!authenticate(p.mfc, 0, p.keys[0])) throw new IOException("auth");
            p.mfc.readBlock(0);
            pollFailures = 0;
        } catch (IOException | RuntimeException e) {
            // One glitch can happen while the figure is still there; two in a row means it's gone.
            if (e instanceof TagLostException || ++pollFailures >= 2) dropPresent(true);
        }
    }

    /** Must run on the io thread. */
    private void dropPresent(boolean notify) {
        if (pollTask != null) {
            pollTask.cancel(false);
            pollTask = null;
        }
        Present p = present;
        present = null;
        if (p == null) return;
        try { p.mfc.close(); } catch (IOException ignored) { }
        if (notify) {
            try {
                JSONObject o = event("removed");
                o.put("uid", p.uidHex);
                sendLive(o);
            } catch (JSONException ignored) { }
        }
    }

    private void writeFigure(String uidHex, String base64, CallbackContext cb) {
        final byte[] data;
        try {
            data = Base64.decode(base64, Base64.DEFAULT);
        } catch (IllegalArgumentException e) {
            fail(cb, "BAD_DATA", "Invalid figure data.");
            return;
        }
        io.execute(() -> {
            Present p = present;
            if (p == null) {
                fail(cb, "NO_FIGURE", "No figure on the phone.");
                return;
            }
            if (!p.uidHex.equalsIgnoreCase(uidHex)) {
                fail(cb, "UID_MISMATCH", "A different figure is on the phone.");
                return;
            }
            if (data.length != DUMP_SIZE) {
                fail(cb, "BAD_DATA", "Figure data must be 1024 bytes.");
                return;
            }
            // Sector 0 blocks 0-1 hold the UID and character ID, and they also
            // feed the per-block encryption keys. If they differ, this data
            // belongs to another figure and must never be written here.
            for (int i = 0; i < 2 * BLOCK_SIZE; i++) {
                if (data[i] != p.dump[i]) {
                    fail(cb, "UID_MISMATCH", "This save belongs to a different figure.");
                    return;
                }
            }
            int written = 0;
            try {
                for (int sector = 1; sector < SECTORS; sector++) {
                    boolean authed = false;
                    int first = p.mfc.sectorToBlock(sector);
                    for (int b = 0; b < BLOCKS_PER_SECTOR - 1; b++) { // skip trailer
                        int block = first + b;
                        int off = block * BLOCK_SIZE;
                        byte[] want = Arrays.copyOfRange(data, off, off + BLOCK_SIZE);
                        byte[] have = Arrays.copyOfRange(p.dump, off, off + BLOCK_SIZE);
                        if (Arrays.equals(want, have)) continue;
                        if (!authed) {
                            if (!authenticate(p.mfc, sector, p.keys[sector])) {
                                throw new IOException("could not unlock sector " + sector);
                            }
                            authed = true;
                        }
                        p.mfc.writeBlock(block, want);
                        byte[] check = p.mfc.readBlock(block);
                        if (!Arrays.equals(check, want)) {
                            throw new IOException("verify failed on block " + block);
                        }
                        System.arraycopy(want, 0, p.dump, off, BLOCK_SIZE);
                        written++;
                    }
                }
            } catch (TagLostException e) {
                fail(cb, "TAG_LOST", "The figure was moved during the write. Put it back to finish saving.");
                dropPresent(true);
                return;
            } catch (IOException | RuntimeException e) {
                fail(cb, "WRITE_FAILED", "Write failed (" + e.getMessage() + "). Try again.");
                return;
            }
            try {
                JSONObject o = new JSONObject();
                o.put("written", written);
                cb.success(o);
            } catch (JSONException e) {
                cb.success();
            }
        });
    }

    // ---- Reader mode / lifecycle -----------------------------------------------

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

    // Reader mode only works while the activity is in the foreground.
    @Override
    public void onPause(boolean multitasking) {
        disableReaderMode();
    }

    @Override
    public void onResume(boolean multitasking) {
        boolean active;
        synchronized (this) { active = mode != Mode.NONE; }
        if (active) enableReaderMode();
    }

    @Override
    public void onDestroy() {
        stopScan();
        stopLive();
        io.shutdown();
    }

    /** Called on a binder thread when a tag enters the field. */
    @Override
    public void onTagDiscovered(Tag tag) {
        Mode m;
        synchronized (this) { m = mode; }
        if (m == Mode.LIVE) {
            io.execute(() -> handleLiveTag(tag));
        } else if (m == Mode.SCAN) {
            handleScanTag(tag);
        }
    }

    private void handleScanTag(Tag tag) {
        CallbackContext cb;
        synchronized (this) { cb = scanCallback; }
        if (cb == null) return;
        try {
            Present p = readFigure(tag, false);
            synchronized (this) {
                if (scanCallback != cb) return; // cancelled while reading
                scanCallback = null;
                mode = Mode.NONE;
            }
            disableReaderMode();
            JSONObject o = new JSONObject();
            o.put("uid", p.uidHex);
            o.put("data", Base64.encodeToString(p.dump, Base64.NO_WRAP));
            o.put("remapped", p.remapped);
            cb.success(o);
        } catch (ScanError e) {
            if (e.retryable) {
                sendKeep(cb, retryEvent(e));
            } else {
                synchronized (this) {
                    if (scanCallback == cb) { scanCallback = null; mode = Mode.NONE; }
                }
                disableReaderMode();
                fail(cb, e.code, e.getMessage());
            }
        } catch (JSONException e) {
            fail(cb, "READ_FAILED", e.getMessage());
        }
    }

    // ---- Reading -----------------------------------------------------------------

    /** Reads all 16 sectors. If keepOpen, the connection stays open for polling/writes. */
    private Present readFigure(Tag tag, boolean keepOpen) throws ScanError {
        byte[] uid = tag.getId();
        MifareClassic mfc = null;
        try {
            mfc = MifareClassic.get(tag);
        } catch (RuntimeException ignored) {
            // Some non-NXP stacks throw here instead of returning null.
        }

        if (mfc == null) {
            // MIFARE Classic tags answer with SAK bit 0x08. If the phone saw that but won't open
            // the tag as MIFARE Classic, the NFC chip is the problem, whatever the phone claims.
            NfcA a = NfcA.get(tag);
            if (a != null && (a.getSak() & 0x08) != 0) {
                throw new ScanError("MIFARE_UNSUPPORTED",
                        "Your phone found the figure but its NFC chip can't read MIFARE Classic tags, "
                                + "which Skylanders figures use." + tagInfo(tag), false);
            }
            throw new ScanError("NOT_A_SKYLANDER", "That tag isn't a Skylanders figure." + tagInfo(tag), true);
        }
        if (uid == null || uid.length < 4 || mfc.getSize() != MifareClassic.SIZE_1K) {
            throw new ScanError("NOT_A_SKYLANDER", "That tag isn't a Skylanders figure." + tagInfo(tag), true);
        }

        byte[] dump = new byte[DUMP_SIZE];
        byte[][] keys = new byte[SECTORS][];
        byte[] keyUid = uid;       // UID the sector keys come from
        byte[] originalBlock0 = null;
        boolean ok = false;
        try {
            mfc.connect();
            mfc.setTimeout(1000);
            for (int sector = 0; sector < SECTORS; sector++) {
                byte[] key = keyA(sector, keyUid);
                boolean opened = authenticate(mfc, sector, key);
                if (!opened && sector == 0 && !hasMifareClassicSupport()) {
                    // Sector 0 uses the same fixed key on every figure, so failing here on a
                    // phone without an NXP chip means the phone can't do MIFARE Classic auth.
                    throw new ScanError("MIFARE_UNSUPPORTED",
                            "Your phone found the figure but can't unlock it. Its NFC chip doesn't support "
                                    + "MIFARE Classic, which Skylanders figures use. Most Samsung phones do.",
                            false);
                }
                if (!opened && sector == 1) {
                    // A copied card that kept its own UID: find the dump it was written from.
                    byte[] block0 = findSourceBlock0(mfc, uid, dump);
                    if (block0 != null) {
                        originalBlock0 = block0;
                        keyUid = Arrays.copyOf(block0, 4);
                        key = keyA(sector, keyUid);
                        opened = true;
                    }
                }
                if (!opened && tryKey(mfc, sector, DEFAULT_KEY)) {
                    // Blank cards ship with FFFFFFFFFFFF; a half-finished write can leave it.
                    key = DEFAULT_KEY;
                    opened = true;
                }
                if (!opened) {
                    throw new ScanError("AUTH_FAILED", sector == 0
                            ? "Couldn't unlock the figure. Lay it flat in the middle of the back of the phone and hold it still."
                            : "Couldn't unlock part of the figure (sector " + sector + "). If it's a card you wrote "
                                    + "yourself, the write may not have finished. Try writing it again.", true);
                }
                keys[sector] = key;
                int first = mfc.sectorToBlock(sector);
                for (int b = 0; b < BLOCKS_PER_SECTOR; b++) {
                    byte[] block = mfc.readBlock(first + b);
                    System.arraycopy(block, 0, dump, (first + b) * BLOCK_SIZE, BLOCK_SIZE);
                }
                // Key A is never readable; put it back so the dump matches the tag.
                System.arraycopy(key, 0, dump, (first + 3) * BLOCK_SIZE, 6);
            }
            if (originalBlock0 != null) System.arraycopy(originalBlock0, 0, dump, 0, BLOCK_SIZE);
            ok = true;
        } catch (TagLostException e) {
            throw new ScanError("TAG_LOST",
                    "The figure moved away too soon. Hold it still against the phone.", true);
        } catch (IOException e) {
            throw new ScanError("READ_FAILED", "Read error (" + e.getMessage() + "). Try again.", true);
        } finally {
            if (!ok || !keepOpen) {
                try { mfc.close(); } catch (IOException ignored) { }
            }
        }
        return new Present(mfc, uid, dump, keys, originalBlock0 != null);
    }

    /**
     * Sector 0 has already been read into dump. Tries the sector 1 key of every
     * shipped dump with the same character and variant ID, and returns the
     * block 0 of the one that unlocks it (sector 1 is left authenticated).
     */
    private byte[] findSourceBlock0(MifareClassic mfc, byte[] uid, byte[] dump) throws IOException {
        JSONObject known = knownFigures;
        if (known == null) return null;
        int charId = (dump[0x10] & 0xFF) | ((dump[0x11] & 0xFF) << 8);
        int variant = (dump[0x1C] & 0xFF) | ((dump[0x1D] & 0xFF) << 8);
        JSONArray list = known.optJSONArray(charId + ":" + variant);
        if (list == null) return null;
        for (int i = 0; i < list.length(); i++) {
            byte[] block0 = fromHex(list.optString(i, ""));
            if (block0 == null || block0.length != BLOCK_SIZE) continue;
            if (Arrays.equals(Arrays.copyOf(block0, 4), Arrays.copyOf(uid, 4))) continue;
            if (tryKey(mfc, 1, keyA(1, block0))) return block0;
        }
        return null;
    }

    /** Tag details for error messages, so bug reports say what the phone saw. */
    private static String tagInfo(Tag tag) {
        StringBuilder b = new StringBuilder(" (");
        NfcA a = NfcA.get(tag);
        if (a != null) {
            byte[] q = a.getAtqa();
            b.append(String.format("SAK %02X, ATQA %02X%02X, ", a.getSak() & 0xff,
                    q.length > 1 ? q[1] : 0, q.length > 0 ? q[0] : 0));
        }
        for (String t : tag.getTechList()) b.append(t.substring(t.lastIndexOf('.') + 1)).append(' ');
        return b.toString().trim() + ")";
    }

    /** One authentication attempt; reconnects after a failure so the next one can run. */
    private static boolean tryKey(MifareClassic mfc, int sector, byte[] key) throws IOException {
        if (mfc.authenticateSectorWithKeyA(sector, key)) return true;
        try { mfc.close(); } catch (IOException ignored) { }
        mfc.connect();
        mfc.setTimeout(1000);
        return false;
    }

    /**
     * A failed authentication halts the tag, so every retry needs a fresh
     * connection. Retrying covers the common case of a figure still settling
     * onto the antenna.
     */
    private static boolean authenticate(MifareClassic mfc, int sector, byte[] key) throws IOException {
        for (int attempt = 0; attempt < 3; attempt++) {
            if (mfc.authenticateSectorWithKeyA(sector, key)) return true;
            try { mfc.close(); } catch (IOException ignored) { }
            mfc.connect();
            mfc.setTimeout(1000);
        }
        return false;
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

    private static byte[] fromHex(String hex) {
        if (hex.length() % 2 != 0) return null;
        byte[] out = new byte[hex.length() / 2];
        for (int i = 0; i < out.length; i++) {
            int hi = Character.digit(hex.charAt(i * 2), 16);
            int lo = Character.digit(hex.charAt(i * 2 + 1), 16);
            if (hi < 0 || lo < 0) return null;
            out[i] = (byte) ((hi << 4) | lo);
        }
        return out;
    }

    private static JSONObject event(String name) {
        JSONObject o = new JSONObject();
        try { o.put("event", name); } catch (JSONException ignored) { }
        return o;
    }

    private static JSONObject retryEvent(ScanError e) {
        JSONObject o = event("retry");
        try {
            o.put("retry", true);
            o.put("code", e.code);
            o.put("message", e.getMessage());
        } catch (JSONException ignored) { }
        return o;
    }

    private void sendLive(JSONObject o) {
        CallbackContext cb;
        synchronized (this) { cb = liveCallback; }
        if (cb != null) sendKeep(cb, o);
    }

    private static void sendKeep(CallbackContext cb, JSONObject o) {
        PluginResult r = new PluginResult(PluginResult.Status.OK, o);
        r.setKeepCallback(true);
        cb.sendPluginResult(r);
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
