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

// All Guest Java lives under one source root. java.* is compiled separately
// only because the JDK module system forbids patching java.base through the
// normal AGP JavaCompile task.
val guestJavaRoot = projectDir.resolve("src/main/java")
val guestJavaCoreRoot = guestJavaRoot.resolve("java")
val guestJavaCoreClasses = layout.buildDirectory.dir("guest-java-core-classes")
val compileGuestJavaCore = tasks.register<JavaCompile>("compileGuestJavaCore") {
    source(fileTree(guestJavaRoot) { include("java/**") })
    classpath = files()
    destinationDirectory.set(guestJavaCoreClasses)
    options.encoding = "UTF-8"
    options.release.set(11)
    options.compilerArgs.addAll(
        listOf(
            "--patch-module",
            "java.base=${guestJavaRoot.absolutePath}",
        ),
    )
}

val guestJavaCoreJar = tasks.register<Jar>("guestJavaCoreJar") {
    dependsOn(compileGuestJavaCore)
    archiveFileName.set("guest-java-core.jar")
    destinationDirectory.set(layout.buildDirectory.dir("guest-java-core"))
    from(guestJavaCoreClasses)
}

dependencies {
    implementation(files(guestJavaCoreJar))
}

afterEvaluate {
    tasks.withType<JavaCompile>().configureEach {
        // Keep java/** out of AGP's normal pass; compileGuestJavaCore owns it.
        if (name != "compileGuestJavaCore") {
            val coreRoot = guestJavaCoreRoot.toPath()
            setSource(source.filter { !it.toPath().startsWith(coreRoot) })
        }
    }
}
