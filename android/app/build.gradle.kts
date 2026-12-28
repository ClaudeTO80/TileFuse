plugins {
    id("com.android.application")
    id("org.jetbrains.kotlin.android")
    id("org.jetbrains.kotlin.plugin.compose")
}

android {
    namespace = "com.tilefuse.app"
    compileSdk = 35
    // Pinned so that local builds and CI compile against the same toolchain.
    ndkVersion = "27.0.12077973"
    defaultConfig {
        applicationId = "com.tilefuse.app"
        minSdk = 26
        targetSdk = 35
        versionCode = 1
        versionName = "0.1.0"
        ndk { abiFilters += listOf("arm64-v8a") }
        externalNativeBuild {
            cmake {
                cppFlags += "-std=c++17"
                // Supplied from gradle.properties or the command line, never hard-coded:
                //   -Ptilefuse.openCvDir=/path/to/OpenCV-android-sdk/sdk/native/jni
                (project.findProperty("tilefuse.openCvDir") as String?)?.let { arguments += "-DOpenCV_DIR=$it" }
                //   -Ptilefuse.depsPrefix=/path/to/prefix   (libpng + zlib for arm64-v8a, see docs/BUILD.md)
                (project.findProperty("tilefuse.depsPrefix") as String?)?.let { arguments += "-DTF_DEPS_PREFIX=$it" }
            }
        }
    }
    buildFeatures { compose = true }
    externalNativeBuild { cmake { path = file("src/main/cpp/CMakeLists.txt"); version = "3.22.1" } }
}

dependencies {
    implementation(platform("androidx.compose:compose-bom:2024.12.01"))
    implementation("androidx.activity:activity-compose:1.9.3")
    implementation("androidx.compose.ui:ui")
    implementation("androidx.compose.ui:ui-tooling-preview")
    implementation("androidx.compose.material3:material3")
    implementation("androidx.lifecycle:lifecycle-viewmodel-compose:2.8.7")
    implementation("org.jetbrains.kotlinx:kotlinx-coroutines-android:1.9.0")
    debugImplementation("androidx.compose.ui:ui-tooling")
}
