// SPDX-FileCopyrightText: 2026 Emre Yıldız
// SPDX-License-Identifier: GPL-3.0-only

package com.eyildizemre.earshot

import java.time.Duration
import java.time.Instant
import org.json.JSONObject
import org.junit.Assert.assertEquals
import org.junit.Assert.assertNull
import org.junit.Test

class QuestionTest {
    private val question = Question(
        id = "ev-1",
        asked = Asked.HEARD,
        events = listOf("ev-1", "ev-2"),
        start = Instant.parse("2026-12-06T18:10:00Z"),
        end = Instant.parse("2026-12-06T18:25:00Z"),
    )
    private val message =
        """{"id": "ev-1", "asked": "heard", "events": ["ev-1", "ev-2"], "start": "2026-12-06T18:10:00Z", "end": "2026-12-06T18:25:00Z"}"""
    private val evening = Instant.parse("2026-12-06T19:00:00Z")

    @Test
    fun parsesAQuestion() {
        assertEquals(question, Question.parse(message))
        assertEquals(question.copy(asked = Asked.MINE), Question.parse(message.replace("heard", "mine")))
    }

    @Test
    fun refusesWhatIsNotAQuestion() {
        assertNull(Question.parse("hello"))
        assertNull(Question.parse(message.replace("2026-12-06T18:10:00Z", "6 Dec")))
        assertNull(Question.parse(message.replace("\"id\": \"ev-1\", ", "")))
        assertNull(Question.parse(message.replace("\"id\": \"ev-1\"", "\"id\": \" \"")))
        assertNull(Question.parse(message.replace("18:10", "18:30")))
        assertNull(Question.parse(message.replace("heard", "why")))
        assertNull(Question.parse(message.replace("[\"ev-1\", \"ev-2\"]", "[]")))
        assertNull(Question.parse(message.replace("ev-2", "ev 2,x=1")))
    }

    @Test
    fun theAnswerIsOneLinePerEventStampedWhenGiven() {
        val at = Instant.parse("2026-12-06T19:00:00.123456789Z")
        assertEquals(
            "selfreport,asked=heard,event=ev-1 answer=\"no_idea\" 1796583600123456789\n" +
                "selfreport,asked=heard,event=ev-2 answer=\"no_idea\" 1796583600123456789",
            question.copy(answer = Answer.NO_IDEA, answeredAt = at).lines(),
        )
    }

    @Test
    fun aNoticeIsOneLine() {
        assertEquals("noticed heard=true 1796583600000000000", Notices.line(evening))
    }

    @Test
    fun keepsWhatItStoresAcrossJson() {
        val answered = question.copy(answer = Answer.YES, answeredAt = evening, sent = true)
        assertEquals(answered, Question.fromJson(JSONObject(answered.toJson().toString())))
        assertEquals(question, Question.fromJson(JSONObject(question.toJson().toString())))
    }

    @Test
    fun aQuestionStoredByAnOlderVersionIsLeftOut() {
        val old = """{"id": "test-1", "start": "2026-12-06T18:10:00Z", "end": "2026-12-06T18:25:00Z", "note": "", "answer": "roommate", "sent": true}"""
        assertNull(Question.fromJson(JSONObject(old)))
    }

    @Test
    fun aQuestionArrivesOnce() {
        val list = added(emptyList(), question)!!
        assertNull(added(list, question.copy(asked = Asked.MINE)))
    }

    @Test
    fun theSameAnswerTwiceIsOneAnswer() {
        val list = answered(listOf(question), "ev-1", Answer.YES, evening)!!
        assertNull(answered(list, "ev-1", Answer.YES, evening.plusSeconds(1)))
    }

    @Test
    fun aCorrectionIsANewAnswerToSend() {
        val first = answered(listOf(question), "ev-1", Answer.YES, evening)!!
        val sentOnce = sent(first, first.single())!!
        val corrected = answered(sentOnce, "ev-1", Answer.UNSURE, evening.plusSeconds(60))!!.single()
        assertEquals(Answer.UNSURE, corrected.answer)
        assertEquals(evening.plusSeconds(60), corrected.answeredAt)
        assertEquals(false, corrected.sent)
    }

    @Test
    fun anAnswerChangedOnItsWayStaysUnsent() {
        val first = answered(listOf(question), "ev-1", Answer.YES, evening)!!
        val corrected = answered(first, "ev-1", Answer.NO, evening.plusSeconds(5))!!
        assertNull(sent(corrected, first.single()))
    }

    @Test
    fun aQuestionLeavesADayAfterItsWindow() {
        val dayLater = question.end + Duration.ofHours(24)
        val unsent = question.copy(id = "ev-3", answer = Answer.NO, answeredAt = evening)
        val sent = unsent.copy(id = "ev-4", sent = true)
        assertNull(kept(listOf(question, unsent, sent), dayLater.minusSeconds(1)))
        assertEquals(listOf(unsent), kept(listOf(question, unsent, sent), dayLater))
    }
}
