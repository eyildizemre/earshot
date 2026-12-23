// SPDX-FileCopyrightText: 2026 Emre Yıldız
// SPDX-License-Identifier: GPL-3.0-only

package com.eyildizemre.earshot

import android.content.Context
import androidx.core.content.edit
import java.time.Instant

/**
 * The moments the user heard something without being asked, kept until each is
 * sent. The server asks only about sounds the nodes detected, so these are the
 * only trace of the ones they missed.
 */
object Notices {
    private const val FILE = "notices"
    private const val UNSENT = "unsent"

    /** The moment as one line of InfluxDB line protocol. */
    fun line(at: Instant) = "noticed heard=true ${at.nanos()}"

    fun add(context: Context, at: Instant) = update(context) { it + at.toString() }

    fun markSent(context: Context, at: Instant) = update(context) { it - at.toString() }

    fun unsent(context: Context): List<Instant> = stored(context).map(Instant::parse).sorted()

    private fun prefs(context: Context) = context.getSharedPreferences(FILE, Context.MODE_PRIVATE)

    private fun stored(context: Context): Set<String> = prefs(context).getStringSet(UNSENT, null).orEmpty()

    private fun update(context: Context, change: (Set<String>) -> Set<String>) = synchronized(this) {
        prefs(context).edit { putStringSet(UNSENT, change(stored(context))) }
    }
}
