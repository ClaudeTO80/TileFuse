package com.panoramaforge.app;

// Host-side mirror of the Kotlin `object NativePanorama` externals.
// Same class name, same instance methods and signatures, so the JNI symbols in native_bridge.cpp
// bind exactly as they do on Android. Kept in sync manually; see tests/jni/README.md.
public class NativePanorama {
    static { System.loadLibrary("panorama_jni"); }
    public native String nativeVersion();
    public native boolean nativeValidateProjectJson(String json);
    public native long nativeCreateRenderJob();
    public native boolean nativeRunTiledPng(long job, String projectJson, String outputPath, int tileSize);
    public native void nativeCancelRenderJob(long job);
    public native float nativeRenderJobProgress(long job);
    public native String nativeRenderJobDiagnostic(long job);
    public native void nativeReleaseRenderJob(long job);
}
