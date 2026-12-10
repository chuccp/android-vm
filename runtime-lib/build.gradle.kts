plugins {
    id("com.android.application")
}

android {
    namespace = "com.dexvm.guest.base"
    compileSdk = 35

    defaultConfig {
        applicationId = "com.dexvm.guest.base"
        minSdk = 31
        targetSdk = 35
        versionCode = 1
        versionName = "1.0"
    }

    compileOptions {
        sourceCompatibility = JavaVersion.VERSION_17
        targetCompatibility = JavaVersion.VERSION_17
    }
}

val javaBasePatchRoot = projectDir.resolve("src/main/java-base")
val javaBaseClasses = layout.buildDirectory.dir("java-base-classes")
val compileJavaBase = tasks.register<JavaCompile>("compileJavaBase") {
    source(fileTree(javaBasePatchRoot))
    classpath = files()
    destinationDirectory.set(javaBaseClasses)
    options.encoding = "UTF-8"
    options.release.set(11)
    options.compilerArgs.addAll(
        listOf(
            "--patch-module",
            "java.base=${javaBasePatchRoot.absolutePath}",
        ),
    )
}

val javaBaseJar = tasks.register<Jar>("javaBaseJar") {
    dependsOn(compileJavaBase)
    archiveFileName.set("android-java-base.jar")
    destinationDirectory.set(layout.buildDirectory.dir("java-base"))
    from(javaBaseClasses)
}

dependencies {
    implementation(files(javaBaseJar))
}
