// SPDX-FileCopyrightText: 2026 Emre Yıldız
// SPDX-License-Identifier: GPL-3.0-only

package com.eyildizemre.earshot

import android.Manifest
import android.content.Context
import android.os.Build
import android.os.Bundle
import androidx.activity.ComponentActivity
import androidx.activity.compose.rememberLauncherForActivityResult
import androidx.activity.compose.setContent
import androidx.activity.enableEdgeToEdge
import androidx.activity.result.contract.ActivityResultContracts
import androidx.annotation.ChecksSdkIntAtLeast
import androidx.compose.runtime.Composable
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.saveable.rememberSaveable
import androidx.compose.runtime.setValue
import androidx.compose.ui.platform.LocalContext
import com.eyildizemre.earshot.ui.EarshotTheme
import com.eyildizemre.earshot.ui.QuestionsScreen
import com.eyildizemre.earshot.ui.SettingsScreen

class MainActivity : ComponentActivity() {
    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        enableEdgeToEdge()
        setContent { EarshotTheme { App() } }
    }
}

/** The questions, or the settings until the broker's password is in. */
@Composable
private fun App() {
    val context = LocalContext.current
    var settings by rememberSaveable { mutableStateOf(!BrokerSettings.load(context).complete) }
    val askNotifications = rememberLauncherForActivityResult(ActivityResultContracts.RequestPermission()) {}
    LaunchedEffect(Unit) {
        if (askable(context)) askNotifications.launch(Manifest.permission.POST_NOTIFICATIONS)
    }

    if (settings) SettingsScreen(onClose = { settings = false }) else QuestionsScreen(onSettings = { settings = true })
}

/** Whether the notification permission is missing and can be asked for: it exists from Android 13 on. */
@ChecksSdkIntAtLeast(api = Build.VERSION_CODES.TIRAMISU)
fun askable(context: Context) = Build.VERSION.SDK_INT >= Build.VERSION_CODES.TIRAMISU && !Notifications.allowed(context)
