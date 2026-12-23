// SPDX-FileCopyrightText: 2026 Emre Yıldız
// SPDX-License-Identifier: GPL-3.0-only

plugins {
    alias(libs.plugins.android.application)
    alias(libs.plugins.kotlin.compose)
}

android {
    namespace = "com.eyildizemre.earshot"
    compileSdk {
        version = release(37)
    }

    defaultConfig {
        applicationId = "com.eyildizemre.earshot"
        minSdk = 30
        targetSdk = 37
        versionCode = 2
        versionName = "0.2"
    }

    buildTypes {
        release {
            // The app is never published, so the debug key of the machine
            // that builds it is enough.
            signingConfig = signingConfigs.getByName("debug")
        }
    }

    compileOptions {
        sourceCompatibility = JavaVersion.VERSION_11
        targetCompatibility = JavaVersion.VERSION_11
    }
    buildFeatures {
        compose = true
    }
    lint {
        warningsAsErrors = true
        // Notices of newer versions would turn a build red on the day of a
        // release, without any change to the code.
        disable += setOf("AndroidGradlePluginVersion", "GradleDependency", "NewerVersionAvailable")
    }
    packaging {
        resources {
            // Netty's jars each carry these; the duplicates would fail the merge.
            excludes += setOf("META-INF/INDEX.LIST", "META-INF/io.netty.versions.properties")
        }
    }
}

dependencies {
    implementation(platform(libs.androidx.compose.bom))
    implementation(libs.androidx.activity.compose)
    implementation(libs.androidx.compose.material3)
    implementation(libs.androidx.compose.ui)
    implementation(libs.androidx.work.runtime)
    implementation(libs.hivemq.mqtt.client)
    // Adds the client's optional WebSocket transport (Netty's HTTP codec).
    implementation(platform(libs.hivemq.mqtt.client.websocket))
    testImplementation(libs.junit)
    // Android's org.json is a stub in local unit tests; this is the real one.
    testImplementation(libs.json)
}
