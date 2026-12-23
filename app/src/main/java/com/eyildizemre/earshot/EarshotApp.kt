// SPDX-FileCopyrightText: 2026 Emre Yıldız
// SPDX-License-Identifier: GPL-3.0-only

package com.eyildizemre.earshot

import android.app.Application

/** Runs in every start of the app's process: by the user, or by WorkManager for a visit. */
class EarshotApp : Application() {
    override fun onCreate() {
        super.onCreate()
        Questions.load(this)
        Sync.load(this)
        Notifications.createChannel(this)
        Sync.schedule(this)
    }
}
