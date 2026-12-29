# Earshot server

The backend on the VPS: N1 publishes over MQTT, Telegraf writes the messages
to InfluxDB, Grafana shows them. The self-report app on the phone is one more
MQTT client: it takes questions from the broker and publishes its answers
like a node. The asker turns the detected events into those questions.

```
N1 --WSS--> Cloudflare --tunnel--> Mosquitto :9001 --> Telegraf --> InfluxDB <-- Grafana :3000 <-- browser
phone <--WSS--> Cloudflare --tunnel--> Mosquitto :9001 <-- asker <-- InfluxDB
N1, N2, N3 --HTTPS--> Cloudflare --tunnel--> nginx :9080 (firmware images)
```

- **Mosquitto** listens for MQTT over WebSocket on `127.0.0.1:9001`. TLS ends
  at Cloudflare; the tunnel's cloudflared on the host forwards plain
  WebSocket. No anonymous access; each user has a password and an ACL entry.
  Persistent sessions and their queued messages are saved in
  `mosquitto-data/`, so a restart keeps the questions waiting for the phone.
- **Telegraf** subscribes to `earshot/#` and writes to InfluxDB.
- **InfluxDB** has no published port. Bucket `earshot`: 180-day retention,
  7-day shard groups.
- **Grafana** listens on `127.0.0.1:3000`. Everything in it comes from
  `grafana/provisioning/`: the InfluxDB data source with a read-only token,
  the two dashboards, and an alert to Telegram when a node falls silent (see
  "Dashboards and the alert"). No anonymous access: besides the admin, only
  invited viewers (see "Letting someone view the dashboards").
- **The asker** (`asker/`) publishes at most one question every half hour,
  about N1's events of that half hour, picked at random. It keeps no state.
- **nginx** serves the firmware images in `ota/` on `127.0.0.1:9080`,
  read-only, one file per version (see "Releasing firmware").

Public hostnames are routes of the VPS's existing Cloudflare Tunnel `vps`:
`earshot.eyildizemre.com` (Grafana), `earshot-mqtt.eyildizemre.com` (MQTT)
and `earshot-ota.eyildizemre.com` (firmware images). No port is opened in
ufw.

## Message format

N1 publishes for all three nodes under `earshot/<node>` (`n1`, `n2`, `n3`):
InfluxDB line protocol, several lines per message, each line with the node
and its area as tags and a nanosecond timestamp. A second of one node's
bands is one message of five lines; a status line comes once a minute:

```
bands,node=n2,area=kitchen b125=-52.4,b250=-47.1,b500=-44.8,b1k=-46.2,b2k=-51.9,b4k=-58.3,seq=48213i 1797370200000000000
status,node=n2,area=kitchen battery_mv=3712i,usb=false,rssi=-48i,uptime_s=3600i,fw="0.3.0",reset="poweron",ota_failed="" 1797370200000000000
```

Telegraf passes lines through unparsed, so new measurements and fields need
no server change; a field's type, once written, must not change.

| Measurement | Written | Fields |
| --- | --- | --- |
| `bands` | 5 a second for N1 and N2, one line per frame | `b125` to `b4k`: the bands' levels, uncalibrated dBFS, floored at -120. `seq` counts the node's frames; its gaps show lost ESP-NOW packets. `cut`, only on some frames: the milliseconds left out for the node's own radio, which disturbs the lowest bands; the levels are the rest's. At 200, the whole frame, nothing is left out |
| `event` | when a leak starts and again when it ends | see below |
| `door` | at each opening and closing, and every 3 hours | `open` |
| `status` | once a minute for N1 and N2, at each report for N3 | `battery_mv`; `usb`; `rssi`, of the access point for N1, of the node's packets at N1 for the others; `uptime_s`; `fw`; `reset`, the last reset's cause; `ota_failed`, the last version that rolled back. N1 only: `channel` and `bssid` of its access point, `queued`, the messages not yet delivered |
| `power` | when a power cut starts and when it ends | `mains` |
| `link` | when N1's Wi-Fi or broker link goes down or comes back, sent once both are up | `wifi`, `mqtt`, and while Wi-Fi is down `reason`, why it was lost (ESP-IDF's `wifi_err_reason_t`) |
| `config` | when N1 loads its detection settings | the settings (`firmware/src/detect.h`), numbered by `version` |
| `radio` | once a minute, N1 only | how the radio disturbs the microphone: `b125` and `b250` as lists of 5 ms steps around the packets, in dB, for packets received and sent (`kind`), before and after the cut (`stage`); `marks`, how many packets |
| `calibration` | by hand, after a calibration (`docs/calibration.md`) | the correction to add to each band of the node |

An event's two lines carry the same timestamp, the start of its first
matching window, so InfluxDB merges them into one point:

```
event,by=n1,from=kitchen,to=room1 id="ev-kitchen-room1-1797370195300",rule="hold",cfg=1i,n2_b125=-52.7,n1_b125=-63.1,diff_b125=10.4,... 1797370195300000000
event,by=n1,from=kitchen,to=room1 id="ev-kitchen-room1-1797370195300",rule="hold",cfg=1i,n2_b125=-51.9,n1_b125=-62.5,diff_b125=10.6,...,end=1797370212800000000i 1797370195300000000
```

`from` is the area whose sound reached `to`. `rule` says what made the match,
`hold` or `nearmiss`, and `cfg` which `config` version was in force. For
every band, `n1_` and `n2_` are the nodes' mean levels over the event so far
and `diff_` is the source's minus the other's. `by=n1` marks N1's own verdict,
apart from any recomputed later on the server.

The phone's messages come the same way, on `earshot/phone/selfreport`. An
answer is one line for each event its question covers, stamped with the time
it was given. A corrected answer is new lines; the latest one for an event
counts.

```
selfreport,asked=heard,event=ev-kitchen-room1-1797370195300 answer="no_idea" 1797371000000000000
```

`asked` is `heard` ("did you hear it?", for the kitchen's sound in the room)
or `mine` ("was it you?", for the room's sound in the kitchen). `answer` is
one of `yes`, `no`, `unsure`, `no_idea` for `heard`, and one of `me`,
`not_me`, `roommate`, `unsure`, `no_idea` for `mine`. A press of the button
"I heard something just now" is a line of its own, stamped with that moment:

```
noticed heard=true 1797371000000000000
```

Questions for the phone go on `phone/questions`, outside `earshot/`: they are
JSON, which Telegraf would fail to read as line protocol. Publish them with
QoS 1, so the broker keeps them for the phone while it is away. `id` is the
question's own, `events` the ids of the events it covers, `start` and `end`
their window in ISO-8601 UTC:

```json
{"id": "ev-kitchen-room1-1797370195300", "asked": "heard", "events": ["ev-kitchen-room1-1797370195300"], "start": "2026-12-15T21:29:55Z", "end": "2026-12-15T21:30:12Z"}
```

## Secrets

None of them is tracked; all live only on the VPS.

| What | Where | Also kept |
| --- | --- | --- |
| MQTT passwords (`n1`, `telegraf`, `phone`, `asker`, `control`) | hashed in `mosquitto/passwd` | `n1` in the firmware's untracked secrets file, `telegraf` in `.env`, `phone` in the app's settings and the password manager, `asker` in `.env` and the password manager, `control` in the password manager |
| InfluxDB tokens for Telegraf (write), Grafana and the asker (read) | `.env` | nowhere: create new ones if lost |
| Telegram bot token and chat id | `.env` | password manager |
| InfluxDB and Grafana admin passwords | typed at setup | password manager |

Generate MQTT passwords with `openssl rand -hex 24`: hex needs no quoting in
`.env`.

## Setup

Every command below runs on the VPS in `~/earshot` unless marked "laptop".
Requires Docker with the Compose plugin, from Docker's own apt repository.
Mosquitto runs as uid 1000, the `debian` user that owns the files; `id -u`
must print `1000`.

1. **Laptop, from the repository root:** `scp -r server vps:earshot`.
   Later changes go file by file: `scp server/<path> vps:earshot/<path>`.
   After a change in `asker/`: `sudo docker compose up -d --build asker`.

2. **ACL, MQTT passwords and the session store.** Mosquitto refuses to
   start without readable files and warns if others can read them.

   ```sh
   chmod 600 mosquitto/acl
   mp() { sudo docker run --rm -it --user 1000:1000 -v ./mosquitto:/w eclipse-mosquitto:2.1.4-alpine mosquitto_passwd "$@"; }
   mp -c /w/passwd n1        # -c creates the file: first user only
   mp /w/passwd telegraf
   mp /w/passwd phone
   mp /w/passwd asker
   mp /w/passwd control
   ls -l mosquitto           # acl and passwd: -rw------- debian
   mkdir mosquitto-data      # as debian, so Mosquitto can write it
   mkdir ota                 # as debian, so images can be copied in
   ```

3. **InfluxDB alone first**, since the tokens come from it. Compose warns
   that the `.env` variables are not set; that is expected until step 5.

   ```sh
   sudo docker compose up -d influxdb
   sudo docker compose exec influxdb influx setup --org earshot --bucket earshot --username admin --retention 180d
   sudo docker compose exec influxdb influx bucket list --name earshot
   ```

   The list must show retention `4320h0m0s` and shard group duration
   `168h0m0s`. Do not run `influx bucket update` with only
   `--shard-group-duration`: in 2.10.1 it also resets the retention to 30
   days. Always pass `--retention 180d` with it.

4. **Tokens**, with the bucket ID from the list above. Each token is printed
   once; copy it straight into `.env` (next step).

   ```sh
   sudo docker compose exec influxdb influx auth create --org earshot --write-bucket <ID> --description telegraf
   sudo docker compose exec influxdb influx auth create --org earshot --read-bucket <ID> --description grafana
   sudo docker compose exec influxdb influx auth create --org earshot --read-bucket <ID> --description asker
   ```

5. **`.env`**, readable only by its owner:

   ```sh
   install -m 600 /dev/null .env
   nano .env
   ```

   ```
   MQTT_TELEGRAF_PASSWORD=
   INFLUX_TELEGRAF_TOKEN=
   INFLUX_GRAFANA_TOKEN=
   MQTT_ASKER_PASSWORD=
   INFLUX_ASKER_TOKEN=
   TELEGRAM_BOT_TOKEN=
   TELEGRAM_CHAT_ID=
   ```

   The last two are for the alert ("Dashboards and the alert"). Without them
   Grafana runs, but without the alert.

6. **Everything else:**

   ```sh
   sudo docker compose config --quiet && sudo docker compose up -d
   sudo docker compose ps                          # six services, all Up
   sudo docker compose logs telegraf | grep Connected   # Connected [ws://mosquitto:9001]
   ss -tlnp | grep -E ':(3000|9001|9080)'          # 127.0.0.1 only
   ```

7. **Grafana admin password, before any route exists.** Until it is
   changed, anyone could sign in with `admin`/`admin`.
   Laptop: `ssh -N -L 3000:127.0.0.1:3000 vps`, open
   `http://localhost:3000`, sign in as `admin`/`admin`, set the new password.
   Then Connections → Data sources → InfluxDB → Test must report
   "datasource is working. 1 buckets found".

8. **Routes.** Cloudflare dashboard, Networking → Tunnels → `vps` → Routes →
   Add route → Published application, once per row. The subdomain field must never
   be empty: that would route the main site to this server.

   | Subdomain | Service |
   | --- | --- |
   | `earshot` | `http://127.0.0.1:3000` |
   | `earshot-mqtt` | `http://127.0.0.1:9001` |
   | `earshot-ota` | `http://127.0.0.1:9080` |

9. **Check from the laptop:**

   ```sh
   curl -s -o /dev/null -w '%{http_code}\n' https://earshot.eyildizemre.com/login   # 200
   curl -s -i --http1.1 --max-time 5 -H 'Connection: Upgrade' -H 'Upgrade: websocket' \
     -H 'Sec-WebSocket-Version: 13' -H 'Sec-WebSocket-Key: dGhlIHNhbXBsZSBub25jZQ==' \
     -H 'Sec-WebSocket-Protocol: mqtt' https://earshot-mqtt.eyildizemre.com/ | head -1
   # HTTP/1.1 101 Switching Protocols
   curl -s -o /dev/null -w '%{http_code}\n' https://earshot-ota.eyildizemre.com/   # 403: no listing
   ```

   A plain request to the MQTT hostname gets 502: Mosquitto closes any
   connection that is not a WebSocket upgrade.

10. **Swap**, so a memory spike slows the server instead of killing a
    process (the VPS has none by default):

    ```sh
    sudo fallocate -l 1G /swapfile && sudo chmod 600 /swapfile
    sudo mkswap /swapfile && sudo swapon /swapfile
    echo '/swapfile none swap sw 0 0' | sudo tee -a /etc/fstab
    free -h                                         # Swap: 1.0Gi
    ```

## Asking the phone a question by hand

To try the way to the phone and back without a detected event. The first
question reaches the phone only after the app has connected once, which
creates its session; the app does that on saving its settings. Set `start`
and `end` to a recent time: a question more than 24 hours old is dropped.

```sh
read -rsp 'asker password: ' P; echo
sudo docker compose exec mosquitto mosquitto_pub --ws -h localhost -p 9001 -u asker -P "$P" -q 1 \
  -t phone/questions -m '{"id": "test-1", "asked": "heard", "events": ["test-1"], "start": "2026-12-06T18:10:00Z", "end": "2026-12-06T18:25:00Z"}'
unset P
```

## Dashboards and the alert

- **Earshot** (`grafana/provisioning/dashboards/earshot.json`): the sound of
  both areas, the leaks and the door, over the last 24 hours.
- **Earshot, week** (`earshot-week.json`): the leaks hour by hour and the
  phone's answers, over seven days.
- **Node health** (`node-health.json`): firmware, signal, Wi-Fi drops,
  waiting messages, lost frames, batteries and restarts.

Every panel shows the time picked at the top, except "Latest leak", "Door
now" and the "Nodes" table, which show the present.

The files are the source, and Grafana cannot save over them. To change one,
edit the JSON, or copy the dashboard in Grafana, change the copy and export
it as JSON. Grafana reads the dashboards again within seconds of an `scp`; a
change in `alerting/` needs `sudo docker compose restart grafana`.

The queries name the areas `room1` and `kitchen`, as `firmware/src/node.cpp`
does. Some things in the dashboards belong to one installation: in
`earshot.json` and `earshot-week.json` the constant `mounted`, before which
nothing is shown; in `earshot.json` each band's level on a quiet night, in
the query of the first chart; in all three files the time zone,
`Europe/Skopje`.

**The alert** writes to Telegram when N1 or N2 has sent nothing for 10
minutes, or N3 for 7 hours, and again when it is back. It needs a bot:

1. In Telegram, send `/newbot` to @BotFather and follow it. The token it gives
   is `TELEGRAM_BOT_TOKEN`.
2. Open the new bot and write it anything: a bot cannot write first.
3. The number this prints is `TELEGRAM_CHAT_ID`:

   ```sh
   read -rsp 'bot token: ' T; echo
   curl -s "https://api.telegram.org/bot$T/getUpdates" | python3 -c "import json,sys; print({m['message']['chat']['id'] for m in json.load(sys.stdin)['result'] if 'message' in m})"
   unset T
   ```

To test it: Grafana → Alerting → Contact points → Telegram → View → Test.

## Releasing firmware

Every node fetches a new image itself from `earshot-ota`, once N1 has
announced it: the retained `ota/latest` on the broker tells N1, and N1 tells
N2 and N3 after it runs the new version and has confirmed it. Each image is
a file named by its version and never replaced; Cloudflare may cache it.

1. **Laptop:** raise `FW_VERSION` in `firmware/src/version.h`, then run
   `firmware/release.sh`. It builds the image, copies it to `ota/`, checks
   that the server serves it intact, and prints the command for step 2 with
   the version and hash filled in.
2. **VPS:** run that command. It publishes, retained,
   `{"version": "...", "sha256": "..."}` on `ota/latest` as `control`.

A version that does not confirm itself rolls back on that node, which then
never installs it again: release the fix under a new version number.

To withdraw an announcement, for example while nodes are flashed over USB
with a version the announcement would replace, publish an empty retained
message:

```sh
read -rsp 'control password: ' P; echo
sudo docker compose exec mosquitto mosquitto_pub --ws -h localhost -p 9001 -u control -P "$P" -q 1 -r -n -t ota/latest
unset P
```

## Adding or removing an MQTT user

With `mp` defined as in step 2 of the setup; a new user also needs an entry
in `mosquitto/acl`, copied over first.

```sh
mp /w/passwd <user>       # add, or change the password
mp -D /w/passwd <user>    # remove
sudo docker compose restart mosquitto
```

## Letting someone view the dashboards

Others come in as Viewers: they see both dashboards and change nothing. A
Viewer can also query the data source from the browser, since Grafana OSS
has no per-data-source permissions, so they see the same data the
dashboards are drawn from. `GF_AUTH_BASIC_PASSWORD_POLICY` in `compose.yaml`
makes every password set from then on follow Grafana's strong password
policy.

1. Administration → Users and access → Users → Organization users → Invite:
   the person's email, role Viewer, "Send invite email" off, since the
   server sends no mail.
2. The invite then waits under the pending invites, where Copy Invite gives
   its link: send it yourself. The person opens it and sets their own
   password. A link is valid for 24 hours; after that, invite again.

## Removal

```sh
sudo docker compose down -v      # containers and volumes, with all data
sudo docker image prune -a
cd ~ && rm -r ~/earshot
```

Then delete the three routes from the `vps` tunnel and check that their DNS
records are gone. Export the data first if it is still needed.
