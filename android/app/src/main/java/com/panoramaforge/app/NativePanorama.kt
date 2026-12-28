package com.panoramaforge.app

/** JNI entry points. Implemented in src/main/cpp/native_bridge.cpp. */
object NativePanorama {
    init { System.loadLibrary("panorama_jni") }

    external fun nativeVersion(): String
    external fun nativeValidateProjectJson(json: String): Boolean

    /** Returns a render job handle, or 0 on failure. Release it with [nativeReleaseRenderJob]. */
    external fun nativeCreateRenderJob(): Long

    /** Blocking. Call only from a background dispatcher. Returns true when the PNG was written. */
    external fun nativeRunTiledPng(job: Long, projectJson: String, outputPath: String, tileSize: Int): Boolean

    /** Asks a running job to stop at the next row band. Safe from any thread. */
    external fun nativeCancelRenderJob(job: Long)

    /** Progress in [0, 1], or -1 if the handle is unknown or released. */
    external fun nativeRenderJobProgress(job: Long): Float

    external fun nativeRenderJobDiagnostic(job: Long): String

    external fun nativeReleaseRenderJob(job: Long)
}
