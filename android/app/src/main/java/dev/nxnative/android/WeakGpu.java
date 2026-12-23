package dev.nxnative.android;
// PEANUTS: new file. The picture Mario Kart 8 Deluxe starts with on a PowerVR GPU (Moto G56 5G: IMG BXM-8-256): Handheld (the game's own 720p in place of
// Docked's 1080p) at Resolution scale 0.75x, i.e. a 3D picture about 540 rows high, a quarter of Docked's pixels. These are only defaults: Console mode and
// Resolution scale, the game's own or Settings', win as for any game. Not measured on a phone yet. The Upscaler's half is a recommend row of the game's profile.

import android.content.Context;

final class WeakGpu {
    private WeakGpu() {}

    private static final String MK8D = "0100152000022000";
    /** Resolution scale in quarters (ResScale): 0.75x */
    static final int QUARTERS = 3;

    static boolean lighter(Context c, String titleId) { return MK8D.equals(titleId) && powerVr(c); }

    private static boolean powerVr(Context c) {
        if (Recommend.matches("gpu.vendor=0x1010", Prefs.facts(c, Recommend.SYSTEM))) return true;   // the kept facts (the game's process reads them too)
        String g = GpuGl.done() ? GpuGl.name() : null;
        return g != null && g.toLowerCase(java.util.Locale.ROOT).contains("powervr");
    }
}
