plugins {
    id("com.android.application")
}

val guestJavaBootLibraries = configurations.create("guestJavaBootLibraries")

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
val guestJavaExtendedRoot = guestJavaRoot.resolve("javax")
val guestJavaJdkRoot = guestJavaRoot.resolve("jdk")
val guestJavaSunRoot = guestJavaRoot.resolve("sun")
val guestJavaCoreClasses = layout.buildDirectory.dir("guest-java-core-classes")
val compileGuestJavaCore = tasks.register<JavaCompile>("compileGuestJavaCore") {
    source(fileTree(guestJavaRoot) {
        include("java/**")
        include("javax/**")
        include("jdk/**")
        include("sun/**")
    })
    classpath = guestJavaBootLibraries
    destinationDirectory.set(guestJavaCoreClasses)
    sourceCompatibility = JavaVersion.VERSION_17.toString()
    targetCompatibility = JavaVersion.VERSION_17.toString()
    options.encoding = "UTF-8"
    options.compilerArgs.addAll(
        listOf(
            "--patch-module",
            "java.base=${guestJavaRoot.absolutePath}",
            "--add-reads",
            "java.base=ALL-UNNAMED",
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
        Regex("""DEXVM_(?:CORE|FRAMEWORK)_BUILTIN_CLASS\("L([^;]+);"\)""")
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
            setSource(source.filter {
                val path = it.toPath()
                !path.startsWith(coreRoot)
                        && !path.startsWith(extendedRoot)
                        && !path.startsWith(jdkRoot)
                        && !path.startsWith(sunRoot)
            })
        }
    }
}
