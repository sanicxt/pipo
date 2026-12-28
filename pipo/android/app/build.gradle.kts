plugins {
    id("com.android.application")
}

// -PversionName=1.2.3; versionCode packs it as major*1000000 + minor*10000 + patch
// so every release tag maps to a strictly increasing code.
val appVersionName = providers.gradleProperty("versionName").getOrElse("0.2.2")
val appVersionCode = appVersionName.substringBefore('-').split('.').let { parts ->
    val n = parts.map { it.toIntOrNull() ?: 0 } + listOf(0, 0, 0)
    n[0] * 1_000_000 + n[1] * 10_000 + n[2]
}.coerceAtLeast(1)

// The release key comes from CI secrets; without all four, release builds are
// debug-signed so `assembleRelease` still yields an installable APK.
val releaseKeystore = listOf("PIPO_KEYSTORE", "PIPO_KEYSTORE_PASSWORD", "PIPO_KEY_ALIAS", "PIPO_KEY_PASSWORD")
    .map { providers.environmentVariable(it).orNull }
    .takeIf { env -> env.all { !it.isNullOrBlank() } }

val lynxBundle: File = providers.gradleProperty("lynxBundle").orNull?.let { file(it) }
    ?: rootProject.file("../dist/main.lynx.bundle")

abstract class CopyLynxBundle : DefaultTask() {
    @get:InputFiles
    abstract val bundle: ConfigurableFileCollection

    @get:OutputDirectory
    abstract val outputDir: DirectoryProperty

    @TaskAction
    fun copy() {
        val src = bundle.singleFile
        if (!src.isFile) {
            throw GradleException(
                "Lynx bundle not found at ${src.absolutePath}. Run `bun run build` in pipo/ " +
                    "first, or pass -PlynxBundle=/path/to/main.lynx.bundle.",
            )
        }
        val out = outputDir.get().asFile
        out.deleteRecursively()
        out.mkdirs()
        src.copyTo(out.resolve("main.lynx.bundle"), overwrite = true)
    }
}

val copyLynxBundle = tasks.register<CopyLynxBundle>("copyLynxBundle") {
    bundle.from(lynxBundle)
    outputDir.set(layout.buildDirectory.dir("generated/lynxBundle"))
}

android {
    namespace = "com.sanic.pipo"
    compileSdk = 36

    defaultConfig {
        applicationId = "com.sanic.pipo"
        minSdk = 24
        targetSdk = 36
        versionCode = appVersionCode
        versionName = appVersionName
        manifestPlaceholders["usesCleartextTraffic"] = "false"
        ndk {
            abiFilters += "arm64-v8a"
        }
    }

    signingConfigs {
        if (releaseKeystore != null) {
            create("release") {
                storeFile = file(releaseKeystore[0]!!)
                storePassword = releaseKeystore[1]
                keyAlias = releaseKeystore[2]
                keyPassword = releaseKeystore[3]
            }
        }
    }

    buildTypes {
        getByName("debug") {
            // The dev server serves bundles over plain http.
            manifestPlaceholders["usesCleartextTraffic"] = "true"
        }
        getByName("release") {
            isMinifyEnabled = false
            signingConfig = if (releaseKeystore != null) {
                signingConfigs.getByName("release")
            } else {
                signingConfigs.getByName("debug")
            }
            proguardFiles(getDefaultProguardFile("proguard-android-optimize.txt"), "proguard-rules.pro")
        }
    }

    compileOptions {
        sourceCompatibility = JavaVersion.VERSION_17
        targetCompatibility = JavaVersion.VERSION_17
    }

    buildFeatures {
        buildConfig = true
    }

    packaging {
        jniLibs {
            // The APK is downloaded from GitHub releases, so compress the native
            // libraries: about 10 MB instead of 19 MB, at the cost of extracting
            // them on install.
            useLegacyPackaging = true
        }
    }
}

androidComponents {
    onVariants { variant ->
        variant.sources.assets?.addGeneratedSourceDirectory(copyLynxBundle, CopyLynxBundle::outputDir)
    }
}

dependencies {
    val lynx = "4.3.0"
    implementation("org.lynxsdk.lynx:lynx:$lynx")
    implementation("org.lynxsdk.lynx:lynx-jssdk:$lynx")
    implementation("org.lynxsdk.lynx:lynx-trace:$lynx")
    implementation("org.lynxsdk.lynx:primjs:$lynx")
    implementation("org.lynxsdk.lynx:lynx-service-log:$lynx")
    implementation("org.lynxsdk.lynx:lynx-service-http:$lynx")
    implementation("org.lynxsdk.lynx:lynx-service-image:$lynx")
    // The xelement aggregate holds the generated registry for every element;
    // the app only uses the ones MainActivity.XELEMENTS keeps, so the rest
    // (video/exoplayer, animax/skity, webview, markdown, ...) stay out of the APK.
    implementation("org.lynxsdk.lynx:xelement:$lynx") {
        listOf(
            "xelement-viewpager", "xelement-scroll-coordinator", "xelement-refresh", "xelement-markdown",
            "xelement-blur-view", "xelement-webview", "xelement-video", "xelement-animax",
        ).forEach { exclude(group = "org.lynxsdk.lynx", module = it) }
        exclude(group = "io.github.scwang90", module = "refresh-layout-kernel")
    }
    implementation("org.lynxsdk.lynx:servalsvg:0.0.2")

    implementation("com.squareup.okhttp3:okhttp:4.9.0")
    implementation("com.facebook.fresco:fresco:2.3.0")
    implementation("com.facebook.fresco:animated-gif:2.3.0")
    implementation("com.facebook.fresco:animated-webp:2.3.0")
    implementation("com.facebook.fresco:webpsupport:2.3.0")
    implementation("com.facebook.fresco:animated-base:2.3.0")

    // Lynx pulls appcompat 1.0.0, whose vectordrawable artifacts share a
    // namespace that AGP 9 rejects; a current appcompat replaces them.
    implementation("androidx.appcompat:appcompat:1.7.1")
    implementation("androidx.activity:activity-ktx:1.10.1")
    implementation("androidx.core:core-ktx:1.16.0")
}
