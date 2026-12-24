package dev.nxnative.android;
// PEANUTS: new file. The picture Mario Kart 8 Deluxe starts with on a PowerVR GPU (Moto G56 5G: IMG BXM-8-256): Handheld (the game's own 720p in place of
// Docked's 1080p) at Resolution scale 0.75x, i.e. a 3D picture about 540 rows high, a quarter of Docked's pixels. These are only defaults: Console mode and
// Resolution scale, the game's own or Settings', win as for any game. Not measured on a phone yet. The Upscaler's half is a recommend row of the game's profile.

import android.content.Context;
import java.util.List;

final class WeakGpu {
    private WeakGpu() {}

    private static final String MK8D = "0100152000022000";
    /** Resolution scale in quarters (ResScale): 0.75x */
    static final int QUARTERS = 3;

    static boolean lighter(Context c, String titleId) { return MK8D.equals(titleId) && powerVr(c); }

    /** The replay's switches for this picture, added before env.txt and the game's Extra environment, whose lines win */
    static void env(Context c, String titleId, List<String> env) {
        if (!lighter(c, titleId)) return;
        env.add("DM_VK_CHUNK_PASS=0");   // no render pass cut in the middle: a tile-based GPU stores and loads the pass's targets again at every cut
        env.add("DM_VK_ANISO_MAX=2");    // anisotropic filtering at most 2x
    }

    private static boolean powerVr(Context c) {
        if (Recommend.matches("gpu.vendor=0x1010", Prefs.facts(c, Recommend.SYSTEM))) return true;   // the kept facts (the game's process reads them too)
        String g = GpuGl.done() ? GpuGl.name() : null;
        return g != null && g.toLowerCase(java.util.Locale.ROOT).contains("powervr");
    }
}
