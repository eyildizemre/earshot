# earshot server

The backend on the VPS: N1 publishes over MQTT, Telegraf writes the messages
to InfluxDB, Grafana shows them.

```
N1 --WSS--> Cloudflare --tunnel--> Mosquitto :9001 --> Telegraf --> InfluxDB <-- Grafana :3000 <-- browser
```

- **Mosquitto** listens for MQTT over WebSocket on `127.0.0.1:9001`. TLS ends
  at Cloudflare; the tunnel's cloudflared on the host forwards plain
  WebSocket. No anonymous access; each user has a password and an ACL entry.
- **Telegraf** subscribes to `earshot/#` and writes to InfluxDB.
- **InfluxDB** has no published port. Bucket `earshot`: 180-day retention,
  7-day shard groups.
- **Grafana** listens on `127.0.0.1:3000`. Its InfluxDB data source is
  provisioned from `grafana/provisioning/` with a read-only token.

Public hostnames are routes of the VPS's existing Cloudflare Tunnel `vps`:
`earshot.eyildizemre.com` (Grafana) and `earshot-mqtt.eyildizemre.com`
(MQTT). No port is opened in ufw.

## Message format

Nodes publish one line of InfluxDB line protocol per message, under
`earshot/<node>/...`, with the node as a tag and a nanosecond timestamp:

```
level,node=n2 dbfs=-42.5 1795643478000000000
```

Telegraf passes lines through unparsed, so new measurements and fields need
no server change.

## Secrets

None of them is tracked; all live only on the VPS.

| What | Where | Also kept |
| --- | --- | --- |
| MQTT passwords (`n1`, `telegraf`, `wokwi`) | hashed in `mosquitto/passwd` | `n1` in the firmware's untracked secrets file, `telegraf` in `.env`, `wokwi` in the Wokwi project until the user is removed |
| InfluxDB tokens for Telegraf (write) and Grafana (read) | `.env` | nowhere: create new ones if lost |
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

2. **ACL and MQTT passwords.** Mosquitto refuses to start without readable
   files and warns if others can read them.

   ```sh
   chmod 600 mosquitto/acl
   mp() { sudo docker run --rm -it --user 1000:1000 -v ./mosquitto:/w eclipse-mosquitto:2.1.4-alpine mosquitto_passwd "$@"; }
   mp -c /w/passwd n1        # -c creates the file: first user only
   mp /w/passwd telegraf
   mp /w/passwd wokwi
   ls -l mosquitto           # acl and passwd: -rw------- debian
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
   ```

6. **Everything else:**

   ```sh
   sudo docker compose config --quiet && sudo docker compose up -d
   sudo docker compose ps                          # four services, all Up
   sudo docker compose logs telegraf | grep Connected   # Connected [ws://mosquitto:9001]
   ss -tlnp | grep -E ':(3000|9001)'               # 127.0.0.1 only
   ```

7. **Grafana admin password, before any route exists.** Until it is
   changed, anyone could sign in with `admin`/`admin`.
   Laptop: `ssh -N -L 3000:127.0.0.1:3000 vps`, open
   `http://localhost:3000`, sign in as `admin`/`admin`, set the new password.
   Then Connections → Data sources → InfluxDB → Test must report
   "datasource is working. 1 buckets found".

8. **Routes.** Cloudflare dashboard, Networking → Tunnels → `vps` → Routes →
   Add route → Published application, twice. The subdomain field must never
   be empty: that would route the main site to this server.

   | Subdomain | Service |
   | --- | --- |
   | `earshot` | `http://127.0.0.1:3000` |
   | `earshot-mqtt` | `http://127.0.0.1:9001` |

9. **Check from the laptop:**

   ```sh
   curl -s -o /dev/null -w '%{http_code}\n' https://earshot.eyildizemre.com/login   # 200
   curl -s -i --http1.1 --max-time 5 -H 'Connection: Upgrade' -H 'Upgrade: websocket' \
     -H 'Sec-WebSocket-Version: 13' -H 'Sec-WebSocket-Key: dGhlIHNhbXBsZSBub25jZQ==' \
     -H 'Sec-WebSocket-Protocol: mqtt' https://earshot-mqtt.eyildizemre.com/ | head -1
   # HTTP/1.1 101 Switching Protocols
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

## Removing the Wokwi user

Once the simulation test is done: delete the `wokwi` lines from
`mosquitto/acl`, copy the file over, then

```sh
sudo docker run --rm --user 1000:1000 -v ./mosquitto:/w eclipse-mosquitto:2.1.4-alpine mosquitto_passwd -D /w/passwd wokwi
sudo docker compose restart mosquitto
sudo docker compose exec influxdb influx delete --bucket earshot \
  --start 1970-01-01T00:00:00Z --stop "$(date -u +%FT%TZ)" --predicate 'node="wokwi"'
```

## Removal

```sh
sudo docker compose down -v      # containers and volumes, with all data
sudo docker image prune -a
cd ~ && rm -r ~/earshot
```

Then delete the two routes from the `vps` tunnel and check that their DNS
records are gone. Export the data first if it is still needed.
