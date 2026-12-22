plugins {
    id("com.android.application") version "8.10.1"
    id("org.jetbrains.kotlin.android") version "2.0.21"
    id("org.jetbrains.kotlin.plugin.compose") version "2.0.21"
}

fun cEnum(header: String, type: String): List<String> =
    providers.fileContents(layout.projectDirectory.file("../../src/$header")).asText.get()
        .let { Regex("""typedef enum\s*\{([^}]*)\}\s*$type;""").find(it)?.groupValues?.get(1) ?: error("Missing enum $type") }
        .split(',').map(String::trim).filter(String::isNotEmpty)
val coreEnums = listOf("core/browse.h" to "BrowseKind", "core/browse.h" to "ItemKind", "core/browse.h" to "SearchFilter",
    "core/app.h" to "ListSort", "core/app.h" to "Action", "core/app.h" to "JamAction", "core/engine.h" to "EngineState", "core/core.h" to "RepeatMode",
    "core/lyrics.h" to "LyricsState", "core/friends.h" to "FriendsState", "core/credits.h" to "CreditsState",
    "core/profile_social.h" to "ProfilePeopleKind", "core/profile_social.h" to "ProfilePersonKind",
    "core/profile_social.h" to "ProfilePeopleFilter", "ui/canvas.h" to "Icon").map { (header, type) -> cEnum(header, type) }
val palette = providers.fileContents(layout.projectDirectory.file("../../src/ui/dark_palette.h")).asText.get()

val appName = providers.fileContents(layout.projectDirectory.file("../../src/core/app_name.h")).asText.get()
    .let { Regex("""(?m)^#define NATIVE_APP_NAME ("[^"]+")$""").find(it)?.groupValues?.get(1)
        ?: error("Missing NATIVE_APP_NAME") }

// NOTE: Mirrors scripts/release_version.py. Stable builds end in 999 and
// prerelease N ends in N, so 0.34.0-beta.3 < 0.34.0-alpha.4 < 0.34.0.
fun androidVersionCode(version: String): Int {
    val match = Regex("""^(\d+)\.(\d+)\.(\d+)(?:-(?:alpha|beta)\.(\d+))?$""").matchEntire(version)
        ?: error("releaseVersion must look like 1.2.3 or 1.2.3-beta.4, got '$version'")
    val (major, minor, patch) = match.groupValues.drop(1).take(3).map(String::toInt)
    val build = match.groupValues[4].ifEmpty { "999" }.toInt()

    require(major in 0..20 && minor in 0..999 && patch in 0..99 && build in 1..999) {
        "releaseVersion $version does not fit the versionCode scheme"
    }

    return major * 100_000_000 + minor * 100_000 + patch * 1_000 + build
}

// NOTE: CI signs releases with one stable key so each new APK installs over
// the previous one. Without these variables (local builds) the debug key is used.
val releaseKeystore = providers.environmentVariable("NATIVE_ANDROID_KEYSTORE").orNull?.takeIf { it.isNotBlank() }

android {
    namespace = "app.nativespotify"
    compileSdk = 35
    ndkVersion = "27.1.12297006"
    defaultConfig {
        applicationId = "app.nativespotify"
        minSdk = 26
        targetSdk = 35
        val releaseVersion = providers.gradleProperty("releaseVersion").orNull
            ?: providers.fileContents(layout.projectDirectory.file("../../VERSION")).asText.get().trim()
        versionCode = androidVersionCode(releaseVersion)
        versionName = releaseVersion
        externalNativeBuild {
            cmake { arguments += "-DNATIVE_VERSION=$releaseVersion" }
        }
        buildConfigField("String", "APP_NAME", appName)
        manifestPlaceholders["appName"] = appName.removeSurrounding("\"")
        ndk { abiFilters.add("arm64-v8a") }
        coreEnums.forEach { names -> names.forEachIndexed { index, name -> buildConfigField("int", name, "$index") } }
        listOf(
            "BODY", "CHROME", "TILE", "SHEET", "HOVER", "SELECTED", "TEXT_SELECTION",
            "BORDER", "CONTROL", "CONTROL_HOVER", "OUTLINE", "TRACK",
            "TEXT", "MUTED", "DISABLED", "ERROR",
            "NOTICE_INFO", "NOTICE_WARNING", "NOTICE_CRITICAL",
            "NOTICE_INFO_BG", "NOTICE_WARNING_BG", "NOTICE_CRITICAL_BG",
            "ACCENT", "ACCENT_HOVER", "ACCENT_TINT", "ACCENT_TINT_HOVER",
            "BRAND", "BRAND_HOVER", "PROGRESS",
            "ART_TINT", "LIKED_HEADER", "LIKED_FROM", "LIKED_TO",
            "COVER_PLAYLIST", "COVER_ALBUM", "COVER_NEUTRAL", "WHITE", "BLACK",
        ).forEach { role ->
            val rgb = Regex("(?m)^#define DARK_$role 0x([0-9a-fA-F]{6})u$")
                .find(palette)?.groupValues?.get(1) ?: error("Missing desktop palette role $role")
            buildConfigField("long", "DARK_$role", "0xFF${rgb}L")
        }
    }
    signingConfigs {
        if (releaseKeystore != null) {
            create("release") {
                storeFile = file(releaseKeystore)
                storePassword = providers.environmentVariable("NATIVE_ANDROID_KEYSTORE_PASSWORD").get()
                keyAlias = providers.environmentVariable("NATIVE_ANDROID_KEY_ALIAS").get()
                keyPassword = providers.environmentVariable("NATIVE_ANDROID_KEY_PASSWORD").get()
            }
        }
    }
    buildTypes {
        getByName("release") {
            isMinifyEnabled = true
            isShrinkResources = true
            proguardFiles(getDefaultProguardFile("proguard-android-optimize.txt"), "proguard-rules.pro")
            signingConfig = signingConfigs.getByName(if (releaseKeystore != null) "release" else "debug")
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
