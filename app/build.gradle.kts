plugins {
    id("com.android.application")
}

android {
    namespace = "com.dexvm.host"
    compileSdk = 35

    defaultConfig {
        applicationId = "com.dexvm.host"
        minSdk = 31
        targetSdk = 35
        versionCode = 1
        versionName = "0.1"

        ndk {
            abiFilters += listOf("arm64-v8a", "x86_64")
        }
        externalNativeBuild {
            cmake {
                arguments += "-DDEXVM_VIEW_DIAG=" +
                        (providers.gradleProperty("dexvmViewDiag")
                            .orNull?.toBoolean() == true).toString().uppercase()
                arguments += "-DDEXVM_CALL_DIAGNOSTICS=" +
                        (providers.gradleProperty("dexvmCallDiagnostics")
                            .orNull?.toBoolean() == true).toString().uppercase()
                arguments += "-DDEXVM_ALLOW_HOST_ABI_GUEST=" +
                        (providers.gradleProperty("dexvmAllowHostAbiGuest")
                            .orNull?.toBoolean() == true).toString().uppercase()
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
