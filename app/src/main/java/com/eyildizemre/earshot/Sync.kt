// SPDX-FileCopyrightText: 2026 Emre Yıldız
// SPDX-License-Identifier: GPL-3.0-only

package com.eyildizemre.earshot

import android.app.AlarmManager
import android.app.Notification
import android.app.NotificationChannel
import android.app.NotificationManager
import android.app.PendingIntent
import android.content.BroadcastReceiver
import android.content.Context
import android.content.Intent
import android.os.SystemClock
import android.util.Log
import androidx.core.content.edit
import androidx.work.Constraints
import androidx.work.ExistingPeriodicWorkPolicy
import androidx.work.ExistingWorkPolicy
import androidx.work.NetworkType
import androidx.work.OneTimeWorkRequestBuilder
import androidx.work.PeriodicWorkRequestBuilder
import androidx.work.WorkManager
import androidx.work.Worker
import androidx.work.WorkerParameters
import java.time.Duration
import java.time.Instant
import java.util.concurrent.TimeUnit
import java.util.concurrent.atomic.AtomicInteger
import kotlin.concurrent.thread
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.flow.StateFlow

/** The outcome of the last visit to the broker, shown on the main screen. */
data class SyncStatus(val at: Instant? = null, val error: String? = null)

/**
 * Visits the broker every 15 minutes or so, and at once when asked: on opening
 * the app and when there is something to send.
 *
 * Each visit sets an alarm for the next, since only an alarm wakes a sleeping
 * phone: WorkManager's jobs wait until the system sees fit, which on some
 * phones is when the user next turns the screen on. An alarm does not survive
 * a restart of the phone, but WorkManager then starts the app to restore its
 * hourly job, and every start of the app sets the alarm as well.
 */
object Sync {
    private const val TAG = "Sync"
    private const val PERIODIC = "poll"
    private val INTERVAL: Duration = Duration.ofMinutes(15)
    private const val ONCE = "sync"
    private const val FILE = "sync"

    private val online = Constraints.Builder().setRequiredNetworkType(NetworkType.CONNECTED).build()
    private val state = MutableStateFlow(SyncStatus())
    val status: StateFlow<SyncStatus> = state

    fun load(context: Context) {
        val prefs = context.getSharedPreferences(FILE, Context.MODE_PRIVATE)
        state.value = SyncStatus(
            at = prefs.getString("at", null)?.let(Instant::parse),
            error = prefs.getString("error", null),
        )
    }

    /** Starts the hourly job, unless it already runs, and sets the alarm if there is a broker to visit. */
    fun schedule(context: Context) {
        val request = PeriodicWorkRequestBuilder<SyncWorker>(1, TimeUnit.HOURS).setConstraints(online).build()
        WorkManager.getInstance(context).enqueueUniquePeriodicWork(PERIODIC, ExistingPeriodicWorkPolicy.UPDATE, request)
        if (BrokerSettings.load(context).complete) setAlarm(context)
    }

    private fun setAlarm(context: Context) {
        val visit = PendingIntent.getBroadcast(
            context,
            0,
            Intent(context, VisitReceiver::class.java),
            PendingIntent.FLAG_IMMUTABLE,
        )
        context.getSystemService(AlarmManager::class.java).setAndAllowWhileIdle(
            AlarmManager.ELAPSED_REALTIME_WAKEUP,
            SystemClock.elapsedRealtime() + INTERVAL.toMillis(),
            visit,
        )
    }

    /**
     * A visit as soon as the phone is online. It takes the place of one still
     * waiting, which after failures may wait minutes or hours for its retry;
     * a visit already under way finishes first.
     */
    fun now(context: Context) {
        val request = OneTimeWorkRequestBuilder<SyncWorker>().setConstraints(online).build()
        WorkManager.getInstance(context).enqueueUniqueWork(ONCE, ExistingWorkPolicy.REPLACE, request)
    }

    /**
     * One visit: stores the questions that arrive, sends the answers and notices
     * not yet sent, drops old questions, and notifies if a new one came. One
     * visit at a time, since a second connection with the same client id would
     * end the first. False if the broker could not be reached.
     */
    fun run(context: Context): Boolean = synchronized(this) {
        val settings = BrokerSettings.load(context)
        if (!settings.complete) return true
        setAlarm(context)
        val answers = Questions.unsent().map { Message(it.lines()) { Questions.markSent(it) } }
        val notices = Notices.unsent(context).map { Message(Notices.line(it)) { Notices.markSent(context, it) } }
        val arrived = AtomicInteger()
        val error = try {
            Broker.visit(
                settings,
                answers + notices,
                onQuestion = { message ->
                    val question = Question.parse(message)
                    if (question == null) Log.w(TAG, "Not a question: $message")
                    else if (Questions.add(question)) arrived.incrementAndGet()
                },
            )
            null
        } catch (e: Exception) {
            Log.w(TAG, "Visit failed", e)
            e.message ?: e.javaClass.simpleName
        }
        record(context, SyncStatus(Instant.now(), error))
        val dropped = Questions.prune()
        val open = Questions.open().size
        // Questions stored before a connection broke are new all the same.
        if (arrived.get() > 0) Notifications.show(context, open)
        else if (dropped && open == 0) Notifications.cancel(context)
        return error == null
    }

    private fun record(context: Context, status: SyncStatus) {
        context.getSharedPreferences(FILE, Context.MODE_PRIVATE).edit {
            putString("at", status.at?.toString())
            putString("error", status.error)
        }
        state.value = status
    }
}

/** Receives the alarm. The phone stays awake until the visit is over. */
class VisitReceiver : BroadcastReceiver() {
    override fun onReceive(context: Context, intent: Intent) {
        val result = goAsync()
        thread {
            try {
                Sync.run(context.applicationContext)
            } finally {
                result.finish()
            }
        }
    }
}

class SyncWorker(context: Context, params: WorkerParameters) : Worker(context, params) {
    override fun doWork(): Result = if (Sync.run(applicationContext)) Result.success() else Result.retry()
}

/** The one notification the app posts, silent at any hour: how many questions are open. */
object Notifications {
    private const val CHANNEL = "questions"
    private const val ID = 1

    fun createChannel(context: Context) {
        val channel = NotificationChannel(
            CHANNEL,
            context.getString(R.string.channel_questions),
            NotificationManager.IMPORTANCE_LOW, // no sound, no vibration
        )
        context.getSystemService(NotificationManager::class.java).createNotificationChannel(channel)
    }

    fun show(context: Context, open: Int) {
        if (open == 0) return cancel(context)
        val intent = PendingIntent.getActivity(
            context,
            0,
            Intent(context, MainActivity::class.java).addFlags(Intent.FLAG_ACTIVITY_NEW_TASK or Intent.FLAG_ACTIVITY_CLEAR_TOP),
            PendingIntent.FLAG_IMMUTABLE,
        )
        val notification = Notification.Builder(context, CHANNEL)
            .setSmallIcon(R.drawable.mark)
            .setContentTitle(context.resources.getQuantityString(R.plurals.questions_waiting, open, open))
            .setContentIntent(intent)
            .setAutoCancel(true)
            .build()
        context.getSystemService(NotificationManager::class.java).notify(ID, notification)
    }

    /** False while the user has not allowed them, or has turned them off. */
    fun allowed(context: Context) = context.getSystemService(NotificationManager::class.java).areNotificationsEnabled()

    fun cancel(context: Context) {
        context.getSystemService(NotificationManager::class.java).cancel(ID)
    }
}
