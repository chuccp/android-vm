plugins {
    id("com.android.application")
}

fun nestvmFlag(name: String): Boolean =
    providers.gradleProperty(name).orNull?.toBoolean() == true

android {
    namespace = "com.nestvm.host"
    compileSdk = 35

    defaultConfig {
        applicationId = if (nestvmFlag("nestvmTestSuffix")) "com.bench.vmhost" else "com.nestvm.host"
        minSdk = 31
        targetSdk = 35
        versionCode = 1
        versionName = "0.1"

        ndk {
            abiFilters += listOf("arm64-v8a", "x86_64")
        }
        externalNativeBuild {
            cmake {
                arguments += "-DNESTVM_VIEW_DIAG=" + nestvmFlag("nestvmViewDiag").toString().uppercase()
                arguments += "-DNESTVM_CALL_DIAGNOSTICS=" + nestvmFlag("nestvmCallDiagnostics").toString().uppercase()
                arguments += "-DNESTVM_ALLOW_HOST_ABI_GUEST=" + nestvmFlag("nestvmAllowHostAbiGuest").toString().uppercase()
                arguments += "-DNESTVM_BIG_ALLOC_LOG=" + nestvmFlag("nestvmBigAllocLog").toString().uppercase()
            }
        }
    }

    compileOptions {
        sourceCompatibility = JavaVersion.VERSION_17
        targetCompatibility = JavaVersion.VERSION_17
    }

    // D0.5 起接入 native 构建；CMakeLists 就位后自动启用
    if (file("src/main/cpp/CMakeLists.txt").exists()) {
        externalNativeBuild {
            cmake {
                path = file("src/main/cpp/CMakeLists.txt")
                version = "3.22.1"
            }
        }
    }

    sourceSets {
        getByName("main") {
            assets.directories.add(
                "${layout.buildDirectory.get().asFile}/generated/hostViewAssets")
        }
    }

    buildTypes {
        release {
            isMinifyEnabled = false
        }
    }
}

val copyAndroidBaseAsset = tasks.register<Copy>("copyAndroidBaseAsset") {
    dependsOn(":runtime-lib:assembleDebug")
    from(project(":runtime-lib").layout.buildDirectory.file(
        "outputs/apk/debug/runtime-lib-debug.apk"))
    into(layout.buildDirectory.dir("generated/hostViewAssets"))
    rename { "android-base.apk" }
}

tasks.named("preBuild") {
    dependsOn(copyAndroidBaseAsset)
}
