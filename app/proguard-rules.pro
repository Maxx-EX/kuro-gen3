# KURO Gen3 — native bridge must survive release builds
-keep class dev.kuro.gen3.NativeBridge { *; }
-keepclasseswithmembernames class * {
    native <methods>;
}
-keep class dev.kuro.gen3.GameActivity { *; }
-dontwarn org.jetbrains.annotations.**