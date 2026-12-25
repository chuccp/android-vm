import java.util.zip.ZipEntry
import java.util.zip.ZipFile
import java.util.zip.ZipOutputStream

plugins {
    id("com.android.application")
}

val guestJavaBootLibraries = configurations.create("guestJavaBootLibraries")

// This APK is the guest boot class library. AGP's built-in Kotlin support
// adds kotlin-stdlib to Android runtime classpaths automatically, but the
// runtime itself contains no Kotlin code. Shipping host Kotlin classes would
// shadow the target APK's own (often obfuscated) Kotlin stdlib classes in the
// VM class table, producing NoSuchMethodError for app-local overloads.
configurations.configureEach {
    exclude(group = "org.jetbrains.kotlin", module = "kotlin-stdlib")
    exclude(group = "org.jetbrains.kotlin", module = "kotlin-stdlib-jdk7")
    exclude(group = "org.jetbrains.kotlin", module = "kotlin-stdlib-jdk8")
}

android {
    namespace = "com.nestvm.guest.base"
    compileSdk = 35

    defaultConfig {
        applicationId = "com.nestvm.guest.base"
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
val guestJavaExtendedRoot = guestJavaRoot.resolve("javax")
val guestJavaJdkRoot = guestJavaRoot.resolve("jdk")
val guestJavaSunRoot = guestJavaRoot.resolve("sun")
// org.json is part of the Android framework (and AGP's compile system image
// already contains it in java.base), but it is not part of the guest VM boot
// library unless we compile and package it ourselves. Compile it with the
// guest core to avoid a duplicate-package conflict in the normal Android
// JavaCompile task.
val guestJavaOrgRoot = guestJavaRoot.resolve("org")
val guestJavaCoreClasses = layout.buildDirectory.dir("guest-java-core-classes")
val androidJar = androidComponents.sdkComponents.sdkDirectory.map {
    it.file("platforms/android-35/android.jar")
}
val androidApiStubsJar = layout.buildDirectory.file("android-api-stubs.jar")
val prepareAndroidApiStubs = tasks.register("prepareAndroidApiStubs") {
    inputs.file(androidJar)
    outputs.file(androidApiStubsJar)
    doLast {
        ZipFile(androidJar.get().asFile).use { input ->
            ZipOutputStream(androidApiStubsJar.get().asFile.outputStream()).use { output ->
                for (entry in input.entries()) {
                    if (entry.name.startsWith("android/") && entry.name.endsWith(".class")) {
                        output.putNextEntry(ZipEntry(entry.name))
                        input.getInputStream(entry).use { it.copyTo(output) }
                        output.closeEntry()
                    }
                }
            }
        }
    }
}
val compileGuestJavaCore = tasks.register<JavaCompile>("compileGuestJavaCore") {
    source(fileTree(guestJavaRoot) {
        include("java/**")
        include("javax/**")
        include("jdk/**")
        include("sun/**")
        include("org/**")
        // Android conscrypt/SSLSockets 投影与 javax 同属 java.base 补丁面；
        // 放进本任务与 javax/net/ssl 一起编译，避免 AGP 任务中与 android.jar
        // 的 java.base 模块包冲突。
        include("android/net/ssl/**")
    })
    classpath = guestJavaBootLibraries
    destinationDirectory.set(guestJavaCoreClasses)
    sourceCompatibility = JavaVersion.VERSION_17.toString()
    targetCompatibility = JavaVersion.VERSION_17.toString()
    options.encoding = "UTF-8"
    dependsOn(prepareAndroidApiStubs)
    options.compilerArgs.addAll(
        listOf(
            "--patch-module",
            "java.base=${guestJavaRoot.absolutePath}:${androidApiStubsJar.get().asFile.absolutePath}",
            "--add-reads",
            "java.base=ALL-UNNAMED",
            // Prevent javac from implicitly compiling framework sources found in
            // the patched module path and shadowing AGP's own debug classes with
            // stale copies (e.g. ActivityThread).
            "-implicit:none",
            // android-api-stubs.jar is on the patch path alongside the source
            // tree. Prefer the source copy of android/* when javac resolves
            // symbols, otherwise public stub classes (missing runtime-lib
            // overloads) win over our sources.
            "-Xprefer:source",
        ),
    )
}

val guestJavaCoreJar = tasks.register<Jar>("guestJavaCoreJar") {
    dependsOn(compileGuestJavaCore)
    archiveFileName.set("guest-java-core.jar")
    destinationDirectory.set(layout.buildDirectory.dir("guest-java-core"))
    val builtinClassPatterns = rootProject.file(
        "app/src/main/cpp/core/builtin_classes.def",
    ).readLines().mapNotNull { line ->
        Regex("""NESTVM_(?:CORE|FRAMEWORK)_BUILTIN_CLASS\("L([^;]+);"\)""")
            .find(line)?.groupValues?.get(1)
    }.flatMap { descriptor ->
        // The VM builtin is authoritative. Its nested classes are compiled
        // only to satisfy the restored JDK sources' compile-time API; they
        // cannot be dexed without their nest host (the excluded builtin).
        listOf("$descriptor.class", "$descriptor\$*.class")
    }
    from(guestJavaCoreClasses) {
        exclude(builtinClassPatterns)
    }
}

dependencies {
    guestJavaBootLibraries("com.google.re2j:re2j:1.8")
    implementation("com.google.re2j:re2j:1.8")
    implementation(files(guestJavaCoreJar))
}

afterEvaluate {
    tasks.withType<JavaCompile>().configureEach {
        // Keep java/** out of AGP's normal pass; compileGuestJavaCore owns it.
        if (name != "compileGuestJavaCore") {
            val coreRoot = guestJavaCoreRoot.toPath()
        val extendedRoot = guestJavaExtendedRoot.toPath()
        val jdkRoot = guestJavaJdkRoot.toPath()
        val sunRoot = guestJavaSunRoot.toPath()
        val orgRoot = guestJavaOrgRoot.toPath()
        val androidNetSslRoot = guestJavaRoot.resolve("android/net/ssl").toPath()
        setSource(source.filter {
            val path = it.toPath()
            !path.startsWith(coreRoot)
                    && !path.startsWith(extendedRoot)
                    && !path.startsWith(jdkRoot)
                    && !path.startsWith(sunRoot)
                    && !path.startsWith(orgRoot)
                    && !path.startsWith(androidNetSslRoot)
        })
        }
    }
}
