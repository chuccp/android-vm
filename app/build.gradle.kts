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
                arguments += "-DDEXVM_CALL_DIAGNOSTICS=" +
                        (providers.gradleProperty("dexvmCallDiagnostics")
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
            // boot classpath（runtime.dex）：runtime-libs dex 任务产出自动落位
            //（禁止手抄 app/src/main/assets/runtime.dex——陈旧副本事故根因）
            assets.directories.add(
                "${layout.buildDirectory.get().asFile}/generated/runtimeAssets")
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

dependencies {
    // 宿主物化面：guest androidx DrawerLayout -> 宿主真 DrawerLayout（原生
    // 手势/动画/遮罩），其余 androidx 类由 guest 侧 runtime.dex 提供。
    implementation(project(":host-view-lib"))
}

// runtime.dex -> generated assets（:runtime-libs:dexRuntimeSdk 产出；恒新鲜）
val copyRuntimeDexAssets = tasks.register<Copy>("copyRuntimeDexAssets") {
    dependsOn(":runtime-libs:dexRuntimeSdk")
    from(project(":runtime-libs").layout.buildDirectory.dir("runtime-dex"))
    include("runtime*.dex")
    into(layout.buildDirectory.dir("generated/runtimeAssets"))
}

val copyHostViewPackAsset = tasks.register<Copy>("copyHostViewPackAsset") {
    dependsOn(":host-view-pack:assembleDebug")
    from(project(":host-view-pack").layout.buildDirectory.file(
        "outputs/apk/debug/host-view-pack-debug.apk"))
    into(layout.buildDirectory.dir("generated/hostViewAssets"))
    rename { "host-view-pack.apk" }
}

tasks.named("preBuild") {
    dependsOn(copyRuntimeDexAssets, copyHostViewPackAsset)
}
