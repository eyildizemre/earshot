# SPDX-FileCopyrightText: 2026 Emre Yıldız
# SPDX-License-Identifier: GPL-3.0-only

"""Asks the phone about the leaks N1 detects.

Every half hour this groups N1's events into episodes (events of one area
less than five minutes apart) and publishes one question about one episode
that ended since the round before. When there are several, the one asked
about is picked at random: choosing the loudest would make the level a person
hears look higher than it is.

It keeps no state. Each round looks only at its own half hour, so a restart
neither repeats a question nor has to remember one. Events that reach the
server later than their round, after an outage, are not asked about: by then
nobody remembers.
"""

import csv
import io
import json
import os
import random
import time
import urllib.request
from datetime import UTC, datetime, timedelta
from typing import NamedTuple

from paho.mqtt import MQTTException, publish

ROUND = timedelta(minutes=30)
GAP = timedelta(minutes=5)
LOOK_BACK = timedelta(hours=12)  # longer than any episode

# What to ask about an area's sound; the phone's user lives in room1.
ASKED = {"kitchen": "heard", "room1": "mine"}

INFLUX_URL = "http://influxdb:8086/api/v2/query?org=earshot"
FLUX = """from(bucket: "earshot")
  |> range(start: {start}, stop: {stop})
  |> filter(fn: (r) => r._measurement == "event" and r.by == "n1")
  |> filter(fn: (r) => r._field == "id" or r._field == "end")
  |> toString()
  |> group()
  |> keep(columns: ["_time", "from", "_field", "_value"])"""


class Event(NamedTuple):
    id: str
    area: str  # where the sound came from
    start: datetime
    end: datetime | None  # None while it goes on


def fetch(now):
    """N1's events of the hours before `now`."""
    query = FLUX.format(start=int((now - LOOK_BACK).timestamp()), stop=int(now.timestamp()))
    request = urllib.request.Request(
        INFLUX_URL,
        data=json.dumps({"query": query}).encode(),
        headers={
            "Authorization": f"Token {os.environ['INFLUX_ASKER_TOKEN']}",
            "Content-Type": "application/json",
            "Accept": "application/csv",
        },
    )
    with urllib.request.urlopen(request, timeout=30) as response:
        return parse(response.read().decode())


def parse(table):
    """The events in a query's CSV, which has one row for each field."""
    fields = {}
    for row in csv.DictReader(io.StringIO(table)):
        if row.get("_time"):
            fields.setdefault((row["_time"], row["from"]), {})[row["_field"]] = row["_value"]
    return [
        Event(
            id=values["id"],
            area=area,
            start=datetime.fromisoformat(start),
            end=datetime.fromtimestamp(int(values["end"]) / 1e9, UTC) if "end" in values else None,
        )
        for (start, area), values in fields.items()
        if "id" in values
    ]


def ended(episode):
    # An event without an end that others followed was cut short by a restart.
    return max(event.end or event.start for event in episode)


def episodes(events):
    """The events as episodes, without one that is still going on."""
    found = []
    for area in ASKED:
        episode = []
        for event in sorted((e for e in events if e.area == area), key=lambda e: e.start):
            if episode and event.start - ended(episode) >= GAP:
                found.append(episode)
                episode = []
            episode.append(event)
        if episode and episode[-1].end is not None:
            found.append(episode)
    return found


def due(events, now):
    """The episodes this round can ask about: over for good since the last one."""
    return [episode for episode in episodes(events) if now - ROUND < ended(episode) + GAP <= now]


def question(episode):
    """The message for the phone (server/README.md, "Message format")."""
    return {
        "id": episode[0].id,
        "asked": ASKED[episode[0].area],
        "events": [event.id for event in episode],
        "start": iso(episode[0].start),
        "end": iso(ended(episode)),
    }


def iso(at):
    return at.astimezone(UTC).isoformat(timespec="milliseconds").replace("+00:00", "Z")


def ask(now):
    waiting = due(fetch(now), now)
    if not waiting:
        return
    chosen = question(random.choice(waiting))
    publish.single(
        "phone/questions",
        json.dumps(chosen),
        qos=1,
        hostname="mosquitto",
        port=9001,
        transport="websockets",
        auth={"username": "asker", "password": os.environ["MQTT_ASKER_PASSWORD"]},
    )
    print(f"asked about {chosen['id']} ({len(chosen['events'])} events), one of {len(waiting)} episodes")


def main():
    while True:
        due_at = (time.time() // ROUND.total_seconds() + 1) * ROUND.total_seconds()
        while (left := due_at - time.time()) > 0:
            time.sleep(left)
        try:
            ask(datetime.fromtimestamp(due_at, UTC))
        except (OSError, MQTTException) as error:
            print(f"round skipped: {error}")


if __name__ == "__main__":
    main()
