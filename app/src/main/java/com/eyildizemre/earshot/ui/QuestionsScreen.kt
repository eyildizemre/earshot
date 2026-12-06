package com.eyildizemre.earshot.ui

import androidx.compose.foundation.BorderStroke
import androidx.compose.foundation.background
import androidx.compose.foundation.border
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.PaddingValues
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.safeDrawingPadding
import androidx.compose.foundation.lazy.LazyColumn
import androidx.compose.foundation.lazy.items
import androidx.compose.material3.Text
import androidx.compose.material3.TextButton
import androidx.compose.runtime.Composable
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.collectAsState
import androidx.compose.runtime.getValue
import androidx.compose.runtime.remember
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.res.stringResource
import androidx.compose.ui.text.font.FontStyle
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import com.eyildizemre.earshot.Answer
import com.eyildizemre.earshot.BrokerSettings
import com.eyildizemre.earshot.Notifications
import com.eyildizemre.earshot.Question
import com.eyildizemre.earshot.Questions
import com.eyildizemre.earshot.R
import com.eyildizemre.earshot.Sync
import com.eyildizemre.earshot.SyncStatus
import java.time.Instant
import java.time.ZoneId
import java.time.format.DateTimeFormatter
import java.time.format.FormatStyle

/** The open questions first, oldest first; then the answered ones, latest answer first. */
@Composable
fun QuestionsScreen(onSettings: () -> Unit) {
    val context = LocalContext.current
    val questions by Questions.all.collectAsState()
    val status by Sync.status.collectAsState()
    val ready = remember { BrokerSettings.load(context).complete }
    LaunchedEffect(Unit) { if (ready) Sync.now(context) }

    val open = questions.filter { it.answer == null }.sortedBy { it.start }
    val answered = questions.filter { it.answer != null }.sortedByDescending { it.answeredAt }
    val onAnswer = { question: Question, answer: Answer ->
        if (Questions.answer(question.id, answer)) {
            Sync.now(context)
            Notifications.show(context, Questions.open().size)
        }
    }

    Column(Modifier.fillMaxSize().background(Palette.background).safeDrawingPadding()) {
        Header(stringResource(R.string.settings), onSettings)
        Row(
            Modifier.fillMaxWidth().padding(start = 20.dp, end = 8.dp, top = 4.dp),
            verticalAlignment = Alignment.CenterVertically,
        ) {
            Text(
                if (ready) statusText(status) else stringResource(R.string.not_set_up),
                color = if (status.error != null || !ready) Palette.error else Palette.muted,
                fontSize = 13.sp,
                modifier = Modifier.weight(1f),
            )
            if (ready) TextButton(onClick = { Sync.now(context) }) { Label(stringResource(R.string.check_now), color = Palette.accent) }
        }
        LazyColumn(
            contentPadding = PaddingValues(start = 16.dp, end = 16.dp, top = 8.dp, bottom = 24.dp),
            verticalArrangement = Arrangement.spacedBy(12.dp),
        ) {
            if (questions.isEmpty()) {
                item { Text(stringResource(R.string.no_questions), color = Palette.muted, modifier = Modifier.padding(4.dp)) }
            }
            if (open.isNotEmpty()) {
                item { Section(stringResource(R.string.open), stringResource(R.string.prompt)) }
                items(open, key = { it.id }) { QuestionCard(it, onAnswer) }
            }
            if (answered.isNotEmpty()) {
                item { Section(stringResource(R.string.answered)) }
                items(answered, key = { it.id }) { QuestionCard(it, onAnswer) }
            }
        }
    }
}

@Composable
private fun statusText(status: SyncStatus): String {
    val at = status.at ?: return stringResource(R.string.never_checked)
    val time = at.atZone(ZoneId.systemDefault()).format(DateTimeFormatter.ofLocalizedTime(FormatStyle.SHORT))
    return if (status.error == null) {
        stringResource(R.string.checked_at, time)
    } else {
        stringResource(R.string.check_failed, time, status.error)
    }
}

@Composable
private fun Section(name: String, caption: String? = null) {
    Column(Modifier.padding(top = 12.dp, start = 4.dp)) {
        Label(name, color = Palette.accent)
        if (caption != null) Text(caption, color = Palette.text, fontSize = 17.sp, modifier = Modifier.padding(top = 6.dp))
    }
}

/** One question: its window, the server's note, and the four answers, the chosen one marked. */
@Composable
private fun QuestionCard(question: Question, onAnswer: (Question, Answer) -> Unit) {
    Column(
        Modifier
            .fillMaxWidth()
            .border(BorderStroke(1.dp, Palette.line), Corners)
            .background(Palette.surface, Corners)
            .padding(16.dp),
        verticalArrangement = Arrangement.spacedBy(10.dp),
    ) {
        Text(window(question.start, question.end), color = Palette.text, fontSize = 17.sp)
        if (question.note.isNotBlank()) {
            Text(question.note, color = Palette.muted, fontStyle = FontStyle.Italic, fontSize = 14.sp)
        }
        Answer.entries.chunked(2).forEach { row ->
            Row(horizontalArrangement = Arrangement.spacedBy(8.dp)) {
                row.forEach { answer ->
                    Choice(
                        stringResource(answer.label),
                        chosen = question.answer == answer,
                        onClick = { onAnswer(question, answer) },
                        modifier = Modifier.weight(1f),
                    )
                }
            }
        }
        if (question.answer != null) {
            Label(stringResource(if (question.sent) R.string.sent else R.string.sending))
        }
    }
}

private val Answer.label
    get() = when (this) {
        Answer.ME -> R.string.answer_me
        Answer.NOT_ME -> R.string.answer_not_me
        Answer.UNSURE -> R.string.answer_unsure
        Answer.ROOMMATE -> R.string.answer_roommate
    }

/** "Sun, 6 Dec · 21:10 – 21:25" in the phone's zone; the end gets its own date if it falls on another day. */
private fun window(start: Instant, end: Instant): String {
    val zone = ZoneId.systemDefault()
    val date = DateTimeFormatter.ofPattern("EEE, d MMM")
    val time = DateTimeFormatter.ofLocalizedTime(FormatStyle.SHORT)
    val from = start.atZone(zone)
    val to = end.atZone(zone)
    val until = if (to.toLocalDate() == from.toLocalDate()) to.format(time) else "${to.format(date)} · ${to.format(time)}"
    return "${from.format(date)} · ${from.format(time)} – $until"
}
