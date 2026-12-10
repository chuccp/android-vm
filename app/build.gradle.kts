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
    // 手势/动画/遮罩）。Guest 基础类来自 android-base.apk，其余缺失类按需
    // 通过宿主反射窄桥加载；app 不再依赖 runtime.dex。
    implementation(project(":host-view-lib"))
}

val copyHostViewPackAsset = tasks.register<Copy>("copyHostViewPackAsset") {
    dependsOn(":host-view-pack:assembleDebug")
    from(project(":host-view-pack").layout.buildDirectory.file(
        "outputs/apk/debug/host-view-pack-debug.apk"))
    into(layout.buildDirectory.dir("generated/hostViewAssets"))
    rename { "host-view-pack.apk" }
}

val copyAndroidBaseAsset = tasks.register<Copy>("copyAndroidBaseAsset") {
    dependsOn(":runtime-lib:assembleDebug")
    from(project(":runtime-lib").layout.buildDirectory.file(
        "outputs/apk/debug/runtime-lib-debug.apk"))
    into(layout.buildDirectory.dir("generated/hostViewAssets"))
    rename { "android-base.apk" }
}

tasks.named("preBuild") {
    dependsOn(copyHostViewPackAsset, copyAndroidBaseAsset)
}
