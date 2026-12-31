import java.util.Properties

plugins {
  alias(libs.plugins.android.application)
  alias(libs.plugins.compose.compiler)
  alias(libs.plugins.kotlin.serialization)
}

val keystorePropsFile = rootProject.file("keystore.properties")
val keystoreProps = Properties().apply {
  if (keystorePropsFile.exists()) {
    keystorePropsFile.inputStream().use { load(it) }
  }
}

android {
  namespace = "com.yashaswahuh.vitch"
  compileSdk = 36
  defaultConfig {
    applicationId = "com.yashaswahuh.vitch"
    minSdk = 26
    targetSdk = 36
    versionCode = 12
    versionName = "0.5.1"
  }

  signingConfigs {
    create("release") {
      val storePath = keystoreProps.getProperty("storeFile") ?: System.getenv("VITCH_STORE_FILE")
      val storePass = keystoreProps.getProperty("storePassword") ?: System.getenv("VITCH_STORE_PASSWORD")
      val aliasName = keystoreProps.getProperty("keyAlias") ?: System.getenv("VITCH_KEY_ALIAS")
      val keyPass = keystoreProps.getProperty("keyPassword") ?: System.getenv("VITCH_KEY_PASSWORD")
      if (!storePath.isNullOrBlank() && !storePass.isNullOrBlank() && !aliasName.isNullOrBlank() && !keyPass.isNullOrBlank()) {
        storeFile = rootProject.file(storePath)
        storePassword = storePass
        keyAlias = aliasName
        keyPassword = keyPass
      }
    }
  }

  buildTypes {
    release {
      isMinifyEnabled = true
      isShrinkResources = true
      val releaseSigning = signingConfigs.getByName("release")
      if (releaseSigning.storeFile != null) {
        signingConfig = releaseSigning
      }
      proguardFiles(getDefaultProguardFile("proguard-android-optimize.txt"), "proguard-rules.pro")
    }
  }
  compileOptions {
    sourceCompatibility = JavaVersion.VERSION_21
    targetCompatibility = JavaVersion.VERSION_21
  }
  buildFeatures {
    compose = true
    aidl = false
    buildConfig = true
    shaders = false
  }

  packaging {
    resources {
      excludes += "/META-INF/{AL2.0,LGPL2.1}"
    }
  }
}

val vitchApkName = "vitch-${android.defaultConfig.versionName ?: "0.5.1"}.apk"
val copyNamedReleaseApk by tasks.registering(Copy::class) {
  from(layout.buildDirectory.file("outputs/apk/release/app-release.apk"))
  into(layout.buildDirectory.dir("outputs/apk/vitch"))
  rename("app-release.apk", vitchApkName)
}
tasks.matching { it.name == "assembleRelease" }.configureEach {
  finalizedBy(copyNamedReleaseApk)
}

kotlin {
  jvmToolchain(21)
}

dependencies {
  val composeBom = platform(libs.androidx.compose.bom)
  implementation(composeBom)
  androidTestImplementation(composeBom)

  // Core Android dependencies
  implementation(libs.androidx.core.ktx)
  implementation(libs.androidx.lifecycle.runtime.ktx)
  implementation(libs.androidx.activity.compose)

  // Arch Components
  implementation(libs.androidx.lifecycle.runtime.compose)
  implementation(libs.androidx.lifecycle.viewmodel.compose)

  // Compose
  implementation(libs.androidx.compose.ui)
  implementation(libs.androidx.compose.ui.tooling.preview)
  implementation(libs.androidx.compose.material3)
  implementation(libs.androidx.compose.material.icons.extended)

  // Networking & Serialization
  implementation(libs.okhttp)
  implementation(libs.okhttp.sse)
  implementation(libs.kotlinx.serialization.json)
  // Tooling
  debugImplementation(libs.androidx.compose.ui.tooling)
  // Instrumented tests
  androidTestImplementation(libs.androidx.compose.ui.test.junit4)
  debugImplementation(libs.androidx.compose.ui.test.manifest)

  // Local tests: jUnit, coroutines, Android runner
  testImplementation(libs.junit)
  testImplementation(libs.kotlinx.coroutines.test)
  testImplementation(libs.okhttp.mockwebserver)

  // Instrumented tests: jUnit rules and runners
  androidTestImplementation(libs.androidx.test.core)
  androidTestImplementation(libs.androidx.test.ext.junit)
  androidTestImplementation(libs.androidx.test.runner)
  androidTestImplementation(libs.androidx.test.espresso.core)
}
