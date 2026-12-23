// SPDX-FileCopyrightText: 2026 Emre Yıldız
// SPDX-License-Identifier: GPL-3.0-only

package com.eyildizemre.earshot.ui

import android.Manifest
import android.annotation.SuppressLint
import android.content.Context
import android.content.Intent
import android.os.PowerManager
import android.provider.Settings
import androidx.activity.compose.BackHandler
import androidx.activity.compose.rememberLauncherForActivityResult
import androidx.activity.result.contract.ActivityResultContracts
import androidx.compose.foundation.background
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.safeDrawingPadding
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.text.KeyboardOptions
import androidx.compose.foundation.verticalScroll
import androidx.compose.material3.OutlinedTextField
import androidx.compose.material3.OutlinedTextFieldDefaults
import androidx.compose.material3.Text
import androidx.compose.material3.TextButton
import androidx.compose.runtime.Composable
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.saveable.rememberSaveable
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.res.stringResource
import androidx.compose.ui.text.input.KeyboardType
import androidx.compose.ui.text.input.PasswordVisualTransformation
import androidx.compose.ui.text.input.VisualTransformation
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import androidx.core.net.toUri
import androidx.lifecycle.compose.LifecycleResumeEffect
import com.eyildizemre.earshot.BrokerSettings
import com.eyildizemre.earshot.Notifications
import com.eyildizemre.earshot.R
import com.eyildizemre.earshot.askable

/**
 * The broker the app talks to, and what the phone allows it: notifications,
 * and background checks despite battery saving.
 */
@Composable
fun SettingsScreen(onClose: () -> Unit) {
    BackHandler(onBack = onClose)
    val context = LocalContext.current
    val saved = remember { BrokerSettings.load(context) }
    var url by rememberSaveable { mutableStateOf(saved.url) }
    var user by rememberSaveable { mutableStateOf(saved.user) }
    // Never shown again once saved: an empty field keeps the saved password.
    var password by rememberSaveable { mutableStateOf("") }
    val settings = BrokerSettings(url, user, password.ifEmpty { saved.password })

    Column(Modifier.fillMaxSize().background(Palette.background).safeDrawingPadding()) {
        Header(stringResource(R.string.back), onClose)
        Column(
            Modifier.verticalScroll(rememberScrollState()).padding(20.dp),
            verticalArrangement = Arrangement.spacedBy(12.dp),
        ) {
            Label(stringResource(R.string.broker), color = Palette.accent)
            Field(stringResource(R.string.broker_url), url, { url = it }, KeyboardType.Uri)
            Field(stringResource(R.string.user), user, { user = it })
            Field(
                stringResource(R.string.password),
                password,
                { password = it },
                KeyboardType.Password,
                hint = if (saved.password.isNotEmpty()) stringResource(R.string.password_kept) else null,
            )
            MainAction(
                stringResource(R.string.save),
                // The questions screen visits the broker as it opens.
                onClick = {
                    BrokerSettings.save(context, settings)
                    onClose()
                },
                enabled = settings.complete,
                modifier = Modifier.fillMaxWidth(),
            )

            Label(stringResource(R.string.delivery), Modifier.padding(top = 20.dp), color = Palette.accent)
            Permissions(context)
        }
    }
}

@Composable
private fun Field(
    label: String,
    value: String,
    onChange: (String) -> Unit,
    type: KeyboardType = KeyboardType.Text,
    hint: String? = null,
) {
    OutlinedTextField(
        value,
        onChange,
        label = { Text(label) },
        placeholder = hint?.let { { Text(it, color = Palette.muted) } },
        singleLine = true,
        shape = Corners,
        visualTransformation = if (type == KeyboardType.Password) PasswordVisualTransformation() else VisualTransformation.None,
        keyboardOptions = KeyboardOptions(keyboardType = type, autoCorrectEnabled = false),
        colors = OutlinedTextFieldDefaults.colors(
            focusedBorderColor = Palette.accent,
            unfocusedBorderColor = Palette.line,
            focusedLabelColor = Palette.accent,
            unfocusedLabelColor = Palette.muted,
            cursorColor = Palette.accent,
        ),
        modifier = Modifier.fillMaxWidth(),
    )
}

/**
 * Each permission with its state, and a way to grant it while it is missing.
 * The battery exemption is what Play's policy restricts; this app is never on
 * Play, and the phone's battery saving otherwise stops the periodic checks.
 */
@SuppressLint("BatteryLife")
@Composable
private fun Permissions(context: Context) {
    var notifications by remember { mutableStateOf(Notifications.allowed(context)) }
    var unrestricted by remember { mutableStateOf(unrestricted(context)) }
    // Read again whenever the app comes back: from a permission dialog, the
    // system settings, or anywhere else the user changed them.
    LifecycleResumeEffect(Unit) {
        notifications = Notifications.allowed(context)
        unrestricted = unrestricted(context)
        onPauseOrDispose {}
    }
    val askNotifications = rememberLauncherForActivityResult(ActivityResultContracts.RequestPermission()) {}
    // Before Android 13, and once the user has refused twice, only the system settings can allow them.
    val openNotificationSettings = rememberLauncherForActivityResult(ActivityResultContracts.StartActivityForResult()) {}
    val askBattery = rememberLauncherForActivityResult(ActivityResultContracts.StartActivityForResult()) {}

    State(
        stringResource(R.string.notifications),
        if (notifications) stringResource(R.string.allowed) else stringResource(R.string.not_allowed),
        allowed = notifications,
    ) {
        if (askable(context)) {
            askNotifications.launch(Manifest.permission.POST_NOTIFICATIONS)
        } else {
            openNotificationSettings.launch(
                Intent(Settings.ACTION_APP_NOTIFICATION_SETTINGS).putExtra(Settings.EXTRA_APP_PACKAGE, context.packageName),
            )
        }
    }
    State(
        stringResource(R.string.battery),
        if (unrestricted) stringResource(R.string.allowed) else stringResource(R.string.restricted),
        allowed = unrestricted,
    ) {
        askBattery.launch(
            Intent(Settings.ACTION_REQUEST_IGNORE_BATTERY_OPTIMIZATIONS, "package:${context.packageName}".toUri()),
        )
    }
}

@Composable
private fun State(name: String, state: String, allowed: Boolean, onAllow: () -> Unit) {
    Row(Modifier.fillMaxWidth(), verticalAlignment = Alignment.CenterVertically) {
        Column(Modifier.weight(1f)) {
            Text(name, color = Palette.text, fontSize = 16.sp)
            Text(state, color = if (allowed) Palette.muted else Palette.error, fontSize = 13.sp)
        }
        if (!allowed) TextButton(onClick = onAllow) { Label(stringResource(R.string.allow), color = Palette.accent) }
    }
}

private fun unrestricted(context: Context) =
    context.getSystemService(PowerManager::class.java).isIgnoringBatteryOptimizations(context.packageName)
