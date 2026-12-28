// JNI bridge between NativePanorama (Kotlin object) and the C++ core/render modules.
//
// Rules enforced here:
//  - No C++ exception crosses the JNI boundary: every entry point catches and reports.
//  - Render jobs are handles owned by a registry. A running job is kept alive by its
//    shared_ptr, so releasing the handle while a render runs is safe.
//  - Strings are copied out of the JVM and released before any long operation.
#include <jni.h>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <unordered_map>
#include "panorama/project_io.hpp"
#include "panorama/render_job.hpp"
#include "panorama/version.hpp"

namespace {

std::mutex g_jobsMutex;
std::unordered_map<jlong, std::shared_ptr<pf::RenderJob>> g_jobs;
jlong g_nextJobId = 1;

std::shared_ptr<pf::RenderJob> findJob(jlong id) {
    std::lock_guard<std::mutex> lock(g_jobsMutex);
    const auto it = g_jobs.find(id);
    return it == g_jobs.end() ? nullptr : it->second;
}

std::optional<std::string> copyJString(JNIEnv* env, jstring value) {
    if (value == nullptr) return std::nullopt;
    const char* chars = env->GetStringUTFChars(value, nullptr);
    if (chars == nullptr) return std::nullopt;
    std::string copy(chars);
    env->ReleaseStringUTFChars(value, chars);
    return copy;
}

} // namespace

extern "C" JNIEXPORT jstring JNICALL
Java_com_panoramaforge_app_NativePanorama_nativeVersion(JNIEnv* env, jobject) {
    const std::string version = std::string("Panorama Forge native core ") + pf::kVersion;
    return env->NewStringUTF(version.c_str());
}

extern "C" JNIEXPORT jboolean JNICALL
Java_com_panoramaforge_app_NativePanorama_nativeValidateProjectJson(JNIEnv* env, jobject, jstring json) {
    const auto text = copyJString(env, json);
    if (!text) return JNI_FALSE;
    try {
        return pf::deserializeProject(*text).success ? JNI_TRUE : JNI_FALSE;
    } catch (...) {
        return JNI_FALSE;
    }
}

extern "C" JNIEXPORT jlong JNICALL
Java_com_panoramaforge_app_NativePanorama_nativeCreateRenderJob(JNIEnv*, jobject) {
    try {
        std::lock_guard<std::mutex> lock(g_jobsMutex);
        const jlong id = g_nextJobId++;
        g_jobs.emplace(id, std::make_shared<pf::RenderJob>());
        return id;
    } catch (...) {
        return 0;  // 0 is never a valid handle
    }
}

// Blocking. Call from a background thread only. Returns JNI_TRUE when the PNG was written.
extern "C" JNIEXPORT jboolean JNICALL
Java_com_panoramaforge_app_NativePanorama_nativeRunTiledPng(JNIEnv* env, jobject, jlong jobId,
                                                            jstring projectJson, jstring outputPath,
                                                            jint tileSize) {
    const auto job = findJob(jobId);
    if (!job) return JNI_FALSE;
    try {
        const auto json = copyJString(env, projectJson);
        const auto output = copyJString(env, outputPath);
        if (!json || !output) { job->setDiagnostic("Missing project JSON or output path"); return JNI_FALSE; }
        const auto parsed = pf::deserializeProject(*json);
        if (!parsed.success) { job->setDiagnostic("Invalid project: " + parsed.diagnostic); return JNI_FALSE; }
        pf::TiledRenderOptions options;
        options.tileSize = tileSize;
        return job->runTiledPng(parsed.project, *output, options) ? JNI_TRUE : JNI_FALSE;
    } catch (const std::exception& e) {
        job->setDiagnostic(std::string("Render failed: ") + e.what());
        return JNI_FALSE;
    } catch (...) {
        job->setDiagnostic("Render failed: unknown native error");
        return JNI_FALSE;
    }
}

extern "C" JNIEXPORT void JNICALL
Java_com_panoramaforge_app_NativePanorama_nativeCancelRenderJob(JNIEnv*, jobject, jlong jobId) {
    if (const auto job = findJob(jobId)) job->cancel();
}

// Progress in [0,1]; -1 if the handle is unknown or already released.
extern "C" JNIEXPORT jfloat JNICALL
Java_com_panoramaforge_app_NativePanorama_nativeRenderJobProgress(JNIEnv*, jobject, jlong jobId) {
    const auto job = findJob(jobId);
    if (!job) return -1.0f;
    return static_cast<jfloat>(job->progressPerMille()) / 1000.0f;
}

extern "C" JNIEXPORT jstring JNICALL
Java_com_panoramaforge_app_NativePanorama_nativeRenderJobDiagnostic(JNIEnv* env, jobject, jlong jobId) {
    const auto job = findJob(jobId);
    const std::string message = job ? job->diagnostic() : std::string("Unknown render job");
    return env->NewStringUTF(message.c_str());
}

extern "C" JNIEXPORT void JNICALL
Java_com_panoramaforge_app_NativePanorama_nativeReleaseRenderJob(JNIEnv*, jobject, jlong jobId) {
    std::lock_guard<std::mutex> lock(g_jobsMutex);
    g_jobs.erase(jobId);  // a running job survives until its shared_ptr is dropped
}
