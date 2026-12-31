# VItch Companion v0.3.0 R8 / ProGuard Rules

# kotlinx.serialization generated serializers & companion objects
-keepattributes *Annotation*, InnerClasses
-dontnote kotlinx.serialization.AnnotationsKt

-keepclassmembers class kotlinx.serialization.json.** {
    *** Companion;
}
-keepclasseswithmembers class kotlinx.serialization.json.** {
    kotlinx.serialization.KSerializer serializer(...);
}
-keep,includedescriptorclasses class com.yashaswahuh.vitch.data.**$$serializer { *; }
-keepclassmembers class com.yashaswahuh.vitch.data.** {
    *** Companion;
}
-keepclasseswithmembers class com.yashaswahuh.vitch.data.** {
    kotlinx.serialization.KSerializer serializer(...);
}

# WebView @JavascriptInterface callbacks (MapsScreen)
-keepclassmembers class * {
    @android.webkit.JavascriptInterface <methods>;
}

# OkHttp optional platform classes
-dontwarn okhttp3.**
-dontwarn okio.**
-dontwarn org.conscrypt.**
-dontwarn org.openjsse.**
-dontwarn org.bouncycastle.**
