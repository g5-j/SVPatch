# SVPatch ProGuard Rules

# Keep Zygisk module entry points
-keep class com.svpatch.** { *; }

# Keep native methods
-keepclasseswithmembernames class * {
    native <methods>;
}

# Keep JNI classes
-keep class * {
    native <methods>;
}

# Don't optimize native libraries
-keep class * {
    static void zygisk_module_entry(...);
    static void zygisk_companion_entry(...);
}

# Keep LSPlant hooks
-keep class com.svpatch.hooks.** { *; }

# Suppress warnings for internal APIs
-dontwarn android.util.apk.**
-dontwarn com.android.server.pm.**
-dontwarn android.content.pm.PackageParser
-dontwarn android.util.jar.StrictJarFile