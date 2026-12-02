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
        }
        getByName("debug") {
            // 设备考卷 APK 仅用于 debug/exam 流程，release 不携带。
            assets.directories.add(
                "${layout.buildDirectory.get().asFile}/generated/targetAssets")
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
    implementation("androidx.drawerlayout:drawerlayout:1.2.0")
    implementation("androidx.recyclerview:recyclerview:1.3.2")
    implementation("androidx.viewpager2:viewpager2:1.0.0")
}

// target-app-debug.apk -> generated assets（asset 落位；缺则先 :target-app:assembleDebug）
val copyTargetApkAssets = tasks.register<Copy>("copyTargetApkAssets") {
    dependsOn(":target-app:assembleDebug")
    outputs.upToDateWhen { false }
    from(project(":target-app").layout.buildDirectory.dir("outputs/apk/debug"))
    include("target-app-debug.apk")
    into(layout.buildDirectory.dir("generated/targetAssets"))
}

// runtime.dex -> generated assets（:runtime-libs:dexRuntimeSdk 产出；恒新鲜）
val copyRuntimeDexAssets = tasks.register<Copy>("copyRuntimeDexAssets") {
    dependsOn(":runtime-libs:dexRuntimeSdk")
    from(project(":runtime-libs").layout.buildDirectory.dir("runtime-dex"))
    include("runtime*.dex")
    into(layout.buildDirectory.dir("generated/runtimeAssets"))
}

tasks.named("preBuild") { dependsOn(copyRuntimeDexAssets) }
tasks.configureEach {
    if (name == "preDebugBuild") dependsOn(copyTargetApkAssets)
}
