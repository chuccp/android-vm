pluginManagement {
    repositories {
        google()
        mavenCentral()
        gradlePluginPortal()
    }
}

dependencyResolutionManagement {
    // Keep repository selection in one place for all included modules.
    repositoriesMode.set(RepositoriesMode.PREFER_SETTINGS)
    repositories {
        google()
        mavenCentral()
    }
}

rootProject.name = "android-vm"

include(":app")
include(":runtime-lib")
include(":host-view-lib")
include(":host-view-pack")
include(":target-app")
