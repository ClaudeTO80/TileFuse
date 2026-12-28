package com.panoramaforge.app;

import java.awt.image.BufferedImage;
import java.io.File;
import java.nio.file.Files;
import javax.imageio.ImageIO;

// Exercises the real JNI library from a real JVM. Fixtures are generated with ImageIO.
// Prints PASS/FAIL per check and exits non-zero on any failure.
public class JniBridgeTest {
    static int failures = 0;
    static NativePanorama native_ = new NativePanorama();

    static void check(boolean condition, String label) {
        System.out.println((condition ? "ok:   " : "FAIL: ") + label);
        if (!condition) failures++;
    }

    static File dir;

    static File writePng(String name, int w, int h, int seed) throws Exception {
        BufferedImage img = new BufferedImage(w, h, BufferedImage.TYPE_INT_ARGB);
        for (int y = 0; y < h; y++)
            for (int x = 0; x < w; x++) {
                int r = (((x + seed * 7) / 12 + (y + seed * 3) / 12) & 1) == 1 ? 230 : 25;
                int g = (y * 255) / Math.max(1, h - 1);
                int b = (x * 255) / Math.max(1, w - 1);
                img.setRGB(x, y, (255 << 24) | (r << 16) | (g << 8) | b);
            }
        File f = new File(dir, name);
        ImageIO.write(img, "png", f);
        return f;
    }

    static String layer(String id, String uri, int w, int h, double ox, double oy, int z) {
        return "{\"id\":\"" + id + "\",\"sourceUri\":\"" + uri.replace("\\", "\\\\") + "\",\"width\":" + w +
               ",\"height\":" + h + ",\"offsetX\":" + ox + ",\"offsetY\":" + oy +
               ",\"scaleX\":1,\"scaleY\":1,\"rotationDegrees\":0," +
               "\"registration\":[1,0,0,0,1,0,0,0,1],\"crop\":[0,0,1,1],\"zOrder\":" + z +
               ",\"opacity\":1,\"visible\":true}";
    }

    static String project(String... layers) {
        return "{\"schemaVersion\":1,\"id\":\"jni-test\",\"layout\":0,\"preferredProjection\":1," +
               "\"autoCrop\":false,\"finalCrop\":{\"x\":0,\"y\":0,\"width\":1,\"height\":1}," +
               "\"images\":[" + String.join(",", layers) + "]}";
    }

    static int[] pngSize(File f) throws Exception {
        BufferedImage img = ImageIO.read(f);
        return img == null ? null : new int[] { img.getWidth(), img.getHeight() };
    }

    public static void main(String[] args) throws Exception {
        dir = Files.createTempDirectory("pf_jni_test").toFile();
        dir.deleteOnExit();

        check("Panorama Forge native core 0.6.0".equals(native_.nativeVersion()), "nativeVersion reports 0.6.0");

        File a = writePng("a.png", 200, 150, 1);
        File b = writePng("b.png", 200, 150, 2);
        String good = project(layer("a", a.getPath(), 200, 150, 0, 0, 0), layer("b", b.getPath(), 200, 150, 100, 50, 1));
        check(native_.nativeValidateProjectJson(good), "validate accepts a well-formed project");
        check(!native_.nativeValidateProjectJson("not-json"), "validate rejects malformed JSON");
        check(!native_.nativeValidateProjectJson(null), "validate rejects null");

        // 1. Successful export: canvas is the union of both layers (300x200), progress reaches 1.
        long job = native_.nativeCreateRenderJob();
        check(job != 0, "create job returns a non-zero handle");
        File out = new File(dir, "export.png");
        boolean ok = native_.nativeRunTiledPng(job, good, out.getPath(), 256);
        check(ok, "export succeeds");
        check(native_.nativeRenderJobProgress(job) == 1.0f, "progress is 1.0 after success");
        int[] size = out.exists() ? pngSize(out) : null;
        check(size != null && size[0] == 300 && size[1] == 200, "output PNG is 300x200 (got " +
              (size == null ? "none" : size[0] + "x" + size[1]) + ")");
        native_.nativeReleaseRenderJob(job);

        // 2. Invalid project: reported through diagnostic, no exception, no output file.
        job = native_.nativeCreateRenderJob();
        File bad = new File(dir, "bad.png");
        check(!native_.nativeRunTiledPng(job, "{\"schemaVersion\":99}", bad.getPath(), 256), "invalid project is rejected");
        check(native_.nativeRenderJobDiagnostic(job).startsWith("Invalid project"), "diagnostic names invalid project");
        check(!bad.exists(), "no output file for invalid project");

        // 3. Null arguments must not crash the JVM.
        check(!native_.nativeRunTiledPng(job, null, null, 256), "null project and path are rejected");
        check(native_.nativeRenderJobDiagnostic(job).equals("Missing project JSON or output path"), "diagnostic for null arguments");
        native_.nativeReleaseRenderJob(job);

        // 4. Unknown or released handle: safe no-ops with sentinel values.
        check(native_.nativeRenderJobProgress(job) == -1.0f, "released handle reports progress -1");
        check(!native_.nativeRunTiledPng(job, good, out.getPath(), 256), "released handle cannot run");
        native_.nativeCancelRenderJob(job);  // must not throw
        check(native_.nativeRenderJobDiagnostic(job).equals("Unknown render job"), "released handle reports unknown job");

        // 5. Cancellation of a large export from another thread.
        File c1 = writePng("c1.png", 2000, 1500, 3), c2 = writePng("c2.png", 2000, 1500, 4);
        File c3 = writePng("c3.png", 2000, 1500, 5), c4 = writePng("c4.png", 2000, 1500, 6);
        String big = project(layer("c1", c1.getPath(), 2000, 1500, 0, 0, 0), layer("c2", c2.getPath(), 2000, 1500, 2000, 0, 1),
                             layer("c3", c3.getPath(), 2000, 1500, 0, 1500, 2), layer("c4", c4.getPath(), 2000, 1500, 2000, 1500, 3));
        job = native_.nativeCreateRenderJob();
        File cancelOut = new File(dir, "cancelled.png");
        final long jobHandle = job;
        final boolean[] result = { true };
        Thread worker = new Thread(() -> result[0] = native_.nativeRunTiledPng(jobHandle, big, cancelOut.getPath(), 32));
        worker.start();
        long deadline = System.currentTimeMillis() + 60_000;
        while (native_.nativeRenderJobProgress(job) < 0.05f && worker.isAlive() && System.currentTimeMillis() < deadline) Thread.sleep(5);
        native_.nativeCancelRenderJob(job);
        worker.join(60_000);
        check(!worker.isAlive(), "worker returned after cancel");
        check(!result[0], "cancelled export reports failure");
        check(native_.nativeRenderJobDiagnostic(job).equals("Render cancelled"), "diagnostic says cancelled");
        check(!cancelOut.exists() && !new File(cancelOut.getPath() + ".partial").exists(), "cancelled export leaves no files");
        native_.nativeReleaseRenderJob(job);

        // 6. Releasing the handle while a render runs: the run must still finish safely.
        job = native_.nativeCreateRenderJob();
        File survivor = new File(dir, "survivor.png");
        final long survivorHandle = job;
        final boolean[] survived = { false };
        Thread runner = new Thread(() -> survived[0] = native_.nativeRunTiledPng(survivorHandle, big, survivor.getPath(), 512));
        runner.start();
        while (native_.nativeRenderJobProgress(job) < 0.02f && runner.isAlive()) Thread.sleep(5);
        native_.nativeReleaseRenderJob(job);
        runner.join(120_000);
        check(survived[0], "render finishes after its handle is released");
        check(survivor.exists() && pngSize(survivor) != null, "output written after release");

        System.out.println(failures == 0 ? "ALL JNI CHECKS PASSED" : failures + " JNI check(s) FAILED");
        System.exit(failures == 0 ? 0 : 1);
    }
}
