# SPDX-FileCopyrightText: 2026 Emre Yıldız
# SPDX-License-Identifier: GPL-3.0-only

"""Run from this folder: uv run --no-project --with paho-mqtt python -m unittest"""

import unittest
from datetime import UTC, datetime, timedelta

from asker import Event, due, episodes, parse, question

NOON = datetime(2026, 12, 17, 12, 0, tzinfo=UTC)


def event(minute, area="kitchen", length_s=10, over=True):
    start = NOON + timedelta(minutes=minute)
    return Event(f"ev-{area}-{minute}", area, start, start + timedelta(seconds=length_s) if over else None)


def ids(found):
    return [[e.id for e in episode] for episode in found]


class AskerTest(unittest.TestCase):
    def test_groups_events_of_one_area_less_than_five_minutes_apart(self):
        found = episodes([event(0), event(4), event(2, "room1"), event(10)])
        self.assertEqual(ids(found), [["ev-kitchen-0", "ev-kitchen-4"], ["ev-kitchen-10"], ["ev-room1-2"]])

    def test_the_gap_counts_from_the_end(self):
        self.assertEqual(len(episodes([event(0, length_s=600), event(14)])), 1)

    def test_leaves_out_an_episode_still_going_on(self):
        self.assertEqual(episodes([event(0), event(3, over=False)]), [])

    def test_an_event_cut_short_does_not_hold_back_later_ones(self):
        self.assertEqual(ids(episodes([event(0, over=False), event(10)])), [["ev-kitchen-0"], ["ev-kitchen-10"]])

    def test_every_episode_is_due_in_exactly_one_round(self):
        events = [event(m, length_s=0) for m in range(0, 180, 5)]
        rounds = [due(events, NOON + timedelta(minutes=30 * i)) for i in range(8)]
        self.assertEqual([e for r in rounds for e in ids(r)], [[e.id] for e in events])

    def test_waits_until_no_event_can_join(self):
        self.assertEqual(due([event(26, length_s=0)], NOON + timedelta(minutes=30)), [])
        self.assertEqual(len(due([event(25, length_s=0)], NOON + timedelta(minutes=30))), 1)

    def test_the_question(self):
        self.assertEqual(
            question([event(0, "room1"), event(1, "room1")]),
            {
                "id": "ev-room1-0",
                "asked": "mine",
                "events": ["ev-room1-0", "ev-room1-1"],
                "start": "2026-12-17T12:00:00.000Z",
                "end": "2026-12-17T12:01:10.000Z",
            },
        )

    def test_parses_a_query_result(self):
        table = (
            ",result,table,_time,_value,_field,from\r\n"
            ",_result,0,2026-12-17T12:00:00.5Z,1797508810500000000,end,kitchen\r\n"
            ",_result,0,2026-12-17T12:00:00.5Z,ev-1,id,kitchen\r\n"
            ",_result,0,2026-12-17T12:01:00Z,ev-2,id,room1\r\n\r\n"
        )
        start = NOON + timedelta(milliseconds=500)
        self.assertEqual(
            parse(table),
            [
                Event("ev-1", "kitchen", start, start + timedelta(seconds=10)),
                Event("ev-2", "room1", NOON + timedelta(minutes=1), None),
            ],
        )
        self.assertEqual(parse("\r\n"), [])


if __name__ == "__main__":
    unittest.main()
