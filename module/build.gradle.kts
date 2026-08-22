import org.gradle.api.tasks.compile.CppCompile
import org.gradle.api.tasks.compile.CCompile

plugins {
    id("com.android.library")
    id("org.jetbrains.kotlin.android") version "1.9.20"
}

android {
    namespace = "com.svpatch"
    compileSdk = 34

    defaultConfig {
        minSdk = 26
        targetSdk = 34
        versionCode = 10000
        versionName = "1.0.0"
    }

    buildTypes {
        release {
            isMinifyEnabled = false
            proguardFiles(getDefaultProguardFile("proguard-android-optimize.txt"), "proguard-rules.pro")
        }
    }

    externalNativeBuild {
        cmake {
            path("src/main/jni/CMakeLists.txt")
            version("3.22.1")
        }
    }

    packagingOptions {
        jniLibs {
            useLegacyPackaging = true
        }
    }
}

dependencies {
    implementation("org.jetbrains.kotlin:kotlin-stdlib:1.9.20")
}

tasks.withType<CppCompile> {
    compilerArgs.add("-std=c++17")
    compilerArgs.add("-fvisibility=hidden")
    compilerArgs.add("-fvisibility-inlines-hidden")
}

tasks.withType<CCompile> {
    compilerArgs.add("-std=c11")
    compilerArgs.add("-fvisibility=hidden")
}