// SPDX-License-Identifier: MPL-2.0
package com.viron.warehouser;

import android.app.NativeActivity;
import android.content.ContentValues;
import android.content.Context;
import android.content.Intent;
import android.database.Cursor;
import android.media.midi.MidiDevice;
import android.media.midi.MidiDeviceInfo;
import android.media.midi.MidiInputPort;
import android.media.midi.MidiManager;
import android.media.midi.MidiOutputPort;
import android.media.midi.MidiReceiver;
import android.net.Uri;
import android.os.Bundle;
import android.os.Handler;
import android.os.Looper;
import android.provider.MediaStore;
import android.provider.OpenableColumns;
import android.view.View;
import android.widget.Toast;
import java.io.ByteArrayOutputStream;
import java.io.File;
import java.io.InputStream;

// Warehouser Companion: the native app (raylib) runs inside this activity. Java does what only Java can: the
// FM-1's USB-MIDI ports (plugged with an OTG cable) and the file picker.
public class WarehouserActivity extends NativeActivity {
    static { System.loadLibrary("warehouser"); }
    public static native void nativeInit(String dataDir);
    public static native void nativeMidiBytes(byte[] b, int off, int n);
    public static native void nativeMidiName(String name);           // "" = none
    public static native void nativePicked(byte[] data, String name);

    private static final int PICK = 7, CAMERA = 8;
    private Uri shot;                                                // the camera's photo, while it is taken
    private final Handler h = new Handler(Looper.getMainLooper());
    private MidiManager mm;
    private MidiDevice dev;
    private MidiInputPort outPort;                                   // to the FM-1 (its "input port")
    private MidiOutputPort inPort;                                   // from the FM-1
    private final Object lock = new Object();

    @Override protected void onCreate(Bundle b) {
        File d = getExternalFilesDir(null);
        if (d == null) d = getFilesDir();
        nativeInit(d.getAbsolutePath());
        super.onCreate(b);
        hideBars();
    }
    @Override public void onWindowFocusChanged(boolean focus) { super.onWindowFocusChanged(focus); if (focus) hideBars(); }
    private void hideBars() {
        getWindow().getDecorView().setSystemUiVisibility(View.SYSTEM_UI_FLAG_IMMERSIVE_STICKY | View.SYSTEM_UI_FLAG_FULLSCREEN
            | View.SYSTEM_UI_FLAG_HIDE_NAVIGATION | View.SYSTEM_UI_FLAG_LAYOUT_STABLE | View.SYSTEM_UI_FLAG_LAYOUT_HIDE_NAVIGATION | View.SYSTEM_UI_FLAG_LAYOUT_FULLSCREEN);
    }
    void toast(final String s) { runOnUiThread(() -> Toast.makeText(this, s, Toast.LENGTH_LONG).show()); }

    // ---- MIDI: the FM-1 by its port's name (WAREHOUSE PLANET, FM-1), else the first device with both ways
    private static String nameOf(MidiDeviceInfo info) {
        Bundle p = info.getProperties();
        String n = p.getString(MidiDeviceInfo.PROPERTY_NAME);
        if (n == null) n = p.getString(MidiDeviceInfo.PROPERTY_PRODUCT);
        return n == null ? "MIDI device" : n;
    }
    private static boolean isFm1(String n) { String u = n.toUpperCase(); return u.contains("WAREHOUSE") || u.contains("FM-1") || u.contains("FM1"); }

    public boolean midiOpen() {                                      // the native side: CONNECT
        final Object done = new Object();
        final boolean[] ok = { false };
        h.post(() -> {
            try {
                if (mm == null) mm = (MidiManager) getSystemService(Context.MIDI_SERVICE);
                MidiDeviceInfo pick = null;
                if (mm != null) for (MidiDeviceInfo i : mm.getDevices()) {
                    if (i.getInputPortCount() == 0 || i.getOutputPortCount() == 0) continue;
                    if (pick == null || isFm1(nameOf(i))) pick = i;
                }
                if (pick == null) { synchronized (done) { done.notifyAll(); } return; }
                final MidiDeviceInfo info = pick;
                mm.openDevice(info, d -> {
                    if (d != null) synchronized (lock) {
                        dev = d; outPort = d.openInputPort(0); inPort = d.openOutputPort(0);
                        if (inPort != null) inPort.connect(new MidiReceiver() {
                            @Override public void onSend(byte[] m, int off, int n, long ts) { nativeMidiBytes(m, off, n); }
                        });
                        ok[0] = outPort != null && inPort != null;
                        nativeMidiName(ok[0] ? nameOf(info) : "");
                    }
                    synchronized (done) { done.notifyAll(); }
                }, h);
            } catch (Throwable t) { synchronized (done) { done.notifyAll(); } }
        });
        synchronized (done) { try { done.wait(4000); } catch (InterruptedException e) { } }
        return ok[0];
    }
    public void midiClose() {
        synchronized (lock) {
            try { if (inPort != null) inPort.close(); } catch (Exception e) { }
            try { if (outPort != null) outPort.close(); } catch (Exception e) { }
            try { if (dev != null) dev.close(); } catch (Exception e) { }
            inPort = null; outPort = null; dev = null;
        }
    }
    public boolean midiSend(byte[] b) {
        synchronized (lock) {
            if (outPort == null) return false;
            try {                                                    // in pieces: some USB stacks choke on long writes
                for (int o = 0; o < b.length; o += 256) outPort.send(b, o, Math.min(256, b.length - o));
                return true;
            } catch (Exception e) { return false; }
        }
    }
    public boolean midiAlive() { synchronized (lock) { return outPort != null; } }

    // ---- files: a WAV (0), a PNG (1), a .pd (2), a photo taken now (3: the camera app) or one kept (4), its
    // bytes back to the native side (MOD MAKER's cards: the photo is read, then thrown away)
    public void pick(final int kind) {
        if (kind == 3) {
            runOnUiThread(() -> {
                try {
                    ContentValues v = new ContentValues();
                    v.put(MediaStore.Images.Media.DISPLAY_NAME, "warehouse-card.jpg");
                    v.put(MediaStore.Images.Media.MIME_TYPE, "image/jpeg");
                    v.put(MediaStore.Images.Media.RELATIVE_PATH, "Pictures/Warehouse Planet");
                    shot = getContentResolver().insert(MediaStore.Images.Media.EXTERNAL_CONTENT_URI, v);
                    Intent i = new Intent(MediaStore.ACTION_IMAGE_CAPTURE);
                    i.putExtra(MediaStore.EXTRA_OUTPUT, shot);
                    startActivityForResult(i, CAMERA);
                } catch (Exception e) { toast("No camera app"); }
            });
            return;
        }
        runOnUiThread(() -> {
            Intent i = new Intent(Intent.ACTION_OPEN_DOCUMENT);
            i.addCategory(Intent.CATEGORY_OPENABLE);
            i.setType(kind == 4 ? "image/*" : kind == 1 ? "image/png" : kind == 2 ? "*/*" : "audio/*");   // 2: a Pure Data patch (.pd has no type)
            try { startActivityForResult(i, PICK); } catch (Exception e) { toast("No file picker"); }
        });
    }
    @Override protected void onActivityResult(int req, int res, Intent data) {
        super.onActivityResult(req, res, data);
        if (req == CAMERA) {
            final Uri u = shot; shot = null;
            if (u == null) return;
            new Thread(() -> {
                try (InputStream in = getContentResolver().openInputStream(u)) {
                    ByteArrayOutputStream o = new ByteArrayOutputStream();
                    byte[] b = new byte[1 << 16]; int n;
                    while ((n = in.read(b)) > 0) o.write(b, 0, n);
                    if (res == RESULT_OK && o.size() > 0) nativePicked(o.toByteArray(), "card.jpg");
                } catch (Exception e) { if (res == RESULT_OK) toast("Could not read the photo"); }
                try { getContentResolver().delete(u, null, null); } catch (Exception e) { }
            }).start();
            return;
        }
        if (req != PICK || res != RESULT_OK || data == null || data.getData() == null) return;
        final Uri u = data.getData();
        new Thread(() -> {
            String name = "file";
            try (Cursor c = getContentResolver().query(u, new String[] { OpenableColumns.DISPLAY_NAME }, null, null, null)) {
                if (c != null && c.moveToFirst()) name = c.getString(0);
            } catch (Exception e) { }
            try (InputStream in = getContentResolver().openInputStream(u)) {
                ByteArrayOutputStream o = new ByteArrayOutputStream();
                byte[] b = new byte[1 << 16]; int n;
                while ((n = in.read(b)) > 0) { o.write(b, 0, n); if (o.size() > (32 << 20)) throw new Exception("too big"); }
                nativePicked(o.toByteArray(), name);
            } catch (Exception e) { toast("Could not read " + name); }
        }).start();
    }
}
