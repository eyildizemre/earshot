// SPDX-FileCopyrightText: 2026 Emre Yıldız
// SPDX-License-Identifier: GPL-3.0-only

package com.eyildizemre.earshot

import android.content.Context
import androidx.core.content.edit
import com.hivemq.client.mqtt.MqttClient
import com.hivemq.client.mqtt.MqttGlobalPublishFilter
import com.hivemq.client.mqtt.datatypes.MqttQos
import java.net.URI

/** Where and as whom the app connects, as typed into the settings. */
data class BrokerSettings(val url: String, val user: String, val password: String) {
    val complete get() = url.isNotBlank() && user.isNotBlank() && password.isNotEmpty()

    companion object {
        const val DEFAULT_URL = "wss://earshot-mqtt.eyildizemre.com:443/"
        const val DEFAULT_USER = "phone"
        private const val FILE = "broker"

        fun load(context: Context): BrokerSettings {
            val prefs = context.getSharedPreferences(FILE, Context.MODE_PRIVATE)
            return BrokerSettings(
                url = prefs.getString("url", null) ?: DEFAULT_URL,
                user = prefs.getString("user", null) ?: DEFAULT_USER,
                password = prefs.getString("password", null) ?: "",
            )
        }

        fun save(context: Context, settings: BrokerSettings) {
            context.getSharedPreferences(FILE, Context.MODE_PRIVATE).edit {
                putString("url", settings.url.trim())
                putString("user", settings.user.trim())
                putString("password", settings.password)
            }
        }
    }
}

/** One message for the server, and what to do once the broker has it. */
class Message(val payload: String, val onSent: () -> Unit)

/**
 * The app's one way to the server: MQTT over WebSocket, as the nodes use.
 * The broker keeps a persistent session for the app, so questions published
 * while the phone is away wait in it until the next visit.
 */
object Broker {
    /** Outside `earshot/`, which Telegraf reads as line protocol. */
    const val QUESTIONS_TOPIC = "phone/questions"
    const val REPORTS_TOPIC = "earshot/phone/selfreport"

    /** Fixed, since the broker finds the persistent session by it. */
    private const val CLIENT_ID = "earshot-phone"

    /**
     * How long to stay after subscribing. The broker sends the queued questions
     * right after the connection is accepted, but nothing marks the last one.
     */
    private const val LINGER_MS = 3_000L

    /**
     * Connects, hands each question message to [onQuestion], publishes [reports],
     * then disconnects. Throws if the broker cannot be reached or refuses the user.
     */
    fun visit(settings: BrokerSettings, reports: List<Message>, onQuestion: (String) -> Unit) {
        val uri = URI(settings.url.trim())
        val tls = when (uri.scheme) {
            "wss" -> true
            "ws" -> false
            else -> throw IllegalArgumentException("The broker URL must start with ws:// or wss://")
        }
        val client = MqttClient.builder()
            .useMqttVersion3()
            .identifier(CLIENT_ID)
            .serverHost(uri.host)
            .serverPort(if (uri.port != -1) uri.port else if (tls) 443 else 80)
            .webSocketConfig().serverPath(uri.rawPath.removePrefix("/")).applyWebSocketConfig()
            .let { if (tls) it.sslWithDefaultConfig() else it }
            .build()

        // Registered before connecting, so it also receives the session's queued
        // messages. Each is acknowledged only after this returns.
        client.toAsync().publishes(MqttGlobalPublishFilter.ALL) { onQuestion(String(it.payloadAsBytes, Charsets.UTF_8)) }

        val blocking = client.toBlocking()
        blocking.connectWith()
            .cleanSession(false)
            .simpleAuth().username(settings.user).password(settings.password.toByteArray()).applySimpleAuth()
            .send()
        try {
            blocking.subscribeWith().topicFilter(QUESTIONS_TOPIC).qos(MqttQos.AT_LEAST_ONCE).send()
            for (report in reports) {
                blocking.publishWith()
                    .topic(REPORTS_TOPIC)
                    .qos(MqttQos.AT_LEAST_ONCE)
                    .payload(report.payload.toByteArray())
                    .send()
                report.onSent()
            }
            Thread.sleep(LINGER_MS)
        } finally {
            blocking.disconnect()
        }
    }
}
