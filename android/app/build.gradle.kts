plugins {
    id("com.android.application") version "8.10.1"
    id("org.jetbrains.kotlin.android") version "2.0.21"
    id("org.jetbrains.kotlin.plugin.compose") version "2.0.21"
}

/** Constants of a C enum, by name, so Kotlin never hard-codes the core's numbering. */
fun cEnum(header: String, type: String): List<String> =
    providers.fileContents(layout.projectDirectory.file("../../src/$header")).asText.get()
        .let { Regex("typedef enum \\{([^}]*)\\} $type;").find(it)?.groupValues?.get(1) ?: error("Missing enum $type") }
        .split(',').map(String::trim).filter(String::isNotEmpty)
val coreEnums = listOf("core/browse.h" to "BrowseKind", "core/browse.h" to "ItemKind", "core/browse.h" to "SearchFilter",
    "core/app.h" to "ListSort", "core/app.h" to "Action", "core/engine.h" to "EngineState", "core/core.h" to "RepeatMode",
    "core/lyrics.h" to "LyricsState", "ui/canvas.h" to "Icon").map { (header, type) -> cEnum(header, type) }
val palette = providers.fileContents(layout.projectDirectory.file("../../src/ui/dark_palette.h")).asText.get()

val appName = providers.fileContents(layout.projectDirectory.file("../../src/core/app_name.h")).asText.get()
    .let { Regex("""(?m)^#define NATIVE_APP_NAME ("[^"]+")$""").find(it)?.groupValues?.get(1)
        ?: error("Missing NATIVE_APP_NAME") }

android {
    namespace = "app.nativespotify"
    compileSdk = 35
    ndkVersion = "27.1.12297006"
    defaultConfig {
        applicationId = "app.nativespotify"
        minSdk = 26
        targetSdk = 35
        versionCode = 20
        versionName = "0.20.0-beta"
        buildConfigField("String", "APP_NAME", appName)
        manifestPlaceholders["appName"] = appName.removeSurrounding("\"")
        ndk { abiFilters.add("arm64-v8a") }
        coreEnums.forEach { names -> names.forEachIndexed { index, name -> buildConfigField("int", name, "$index") } }
        listOf(
            "BODY", "CHROME", "TILE", "SHEET", "HOVER", "SELECTED", "TEXT_SELECTION",
            "BORDER", "CONTROL", "CONTROL_HOVER", "OUTLINE", "TRACK",
            "TEXT", "MUTED", "DISABLED", "ERROR",
            "ACCENT", "ACCENT_HOVER", "ACCENT_TINT", "ACCENT_TINT_HOVER",
            "BRAND", "BRAND_HOVER", "PROGRESS",
            "ART_TINT", "LIKED_HEADER", "LIKED_FROM", "LIKED_TO",
            "COVER_PLAYLIST", "COVER_ALBUM", "COVER_NEUTRAL",
        ).forEach { role ->
            val rgb = Regex("(?m)^#define DARK_$role 0x([0-9a-fA-F]{6})u$")
                .find(palette)?.groupValues?.get(1) ?: error("Missing desktop palette role $role")
            buildConfigField("long", "DARK_$role", "0xFF${rgb}L")
        }
    }
    buildTypes {
        // Compose is much slower in debug builds; install this one to judge smoothness.
        // It is signed with the local debug key so it upgrades the debug install in place.
        getByName("release") {
            isMinifyEnabled = true
            isShrinkResources = true
            proguardFiles(getDefaultProguardFile("proguard-android-optimize.txt"), "proguard-rules.pro")
            signingConfig = signingConfigs.getByName("debug")
        }
    }
    buildFeatures { compose = true; buildConfig = true }
    compileOptions {
        sourceCompatibility = JavaVersion.VERSION_17
        targetCompatibility = JavaVersion.VERSION_17
    }
    kotlinOptions { jvmTarget = "17" }
    externalNativeBuild { cmake { path = file("src/main/cpp/CMakeLists.txt"); version = "3.22.1" } }
}

dependencies {
    testImplementation("junit:junit:4.13.2")
    // Android's org.json is a stub in JVM unit tests; the snapshot parser needs the real one.
    testImplementation("org.json:json:20240303")
    implementation("androidx.activity:activity-compose:1.10.1")
    implementation(platform("androidx.compose:compose-bom:2024.12.01"))
    implementation("androidx.compose.material3:material3")
    implementation("androidx.compose.material:material-icons-extended")
    implementation("androidx.profileinstaller:profileinstaller:1.4.1")
    implementation("androidx.lifecycle:lifecycle-viewmodel-compose:2.7.0")
    implementation("com.squareup.okhttp3:okhttp:4.12.0")
    implementation("io.coil-kt:coil-compose:2.6.0")
}
