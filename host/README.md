# ホスト側 (Linux)

`/dev/hidraw` に書く CLI ([`usb_status_lamp.py`](usb_status_lamp.py)、Python 3.8 以上、標準ライブラリだけ)、
root なしで書くための udev ルール、状態を定期的に書く systemd サービスの例。
**実機ではまだ試していない** (テストは模擬のデバイスで動く)。

## 入れる

```sh
sudo make install
sudo systemctl enable --now usb-status-lamp
```

`make install` が置くもの:

| 置き場所 | 中身 |
|---|---|
| `/usr/local/bin/usb-status-lamp` | CLI |
| `/usr/local/lib/usb-status-lamp/check-systemd.sh` | 判定スクリプトの例 |
| `/etc/udev/rules.d/60-usb-status-lamp.rules` | hidraw を `usb-status-lamp` グループに渡す。`/dev/usb-status-lamp` という名前を付ける。自動サスペンドを止める |
| `/etc/sysusers.d/usb-status-lamp.conf` | サービス用のユーザー `usb-status-lamp` |
| `/etc/systemd/system/usb-status-lamp.service` | サービス |

自分のユーザーで CLI を使うなら `sudo usermod -aG usb-status-lamp $USER` (入り直しが要る)。
外すときは `sudo make uninstall`。

## コマンド

```sh
usb-status-lamp list                 # つながっているランプの hidraw
usb-status-lamp patterns             # パターンの表 (番号・名前・見た目)
usb-status-lamp set ok               # 名前で: off ok maintenance warning error critical attention busy standby
usb-status-lamp set 4                # 番号で (10 進でも 0x04 でも)
usb-status-lamp set red-fast         # 見た目でも書ける (= critical)。red:fast や red fast も同じ
usb-status-lamp off
usb-status-lamp status               # いまの表示、最後に書いた番号、明るさ、タイムアウト、プロトコルの版
usb-status-lamp brightness 64        # 0..255 (電源を入れ直すと既定に戻る)
usb-status-lamp timeout 120          # 秒。0 で「不明」表示を止める
usb-status-lamp bootloader           # ファームの書き換え用に USB ブートローダーへ
usb-status-lamp run --check CMD      # 常駐: CMD を定期的に動かして、その出力を書く
```

デバイスは VID:PID と製品名で探す。決め打ちするなら `-d /dev/usb-status-lamp` か環境変数 `USB_STATUS_LAMP_DEVICE`。

**`set` で書いたパターンは、書き続けないとタイムアウト (既定 60 秒) で「不明」に変わる。**
手で試すだけなら `usb-status-lamp timeout 0` で止められる。

パターンの表はランプのファームの中にあり、コマンドは同じ表の写しを持っている ([../docs/protocol.md](../docs/protocol.md))。
コマンドが知らない番号も書ける (注意が出る)。ランプが知らない番号は「不明」の表示になり、`status` がそう言う。

## 判定を差し替える

`run` は `--interval` 秒 (既定 20) ごとに `--check` のコマンドを動かす。決まりは 1 つだけ:

> **1 行目にパターンの名前か番号を出して、0 で終わる。** (例: `ok`、`error`、`4`)

それ以外 (0 以外で終わる、何も出さない、知らない名前、10 秒で終わらない) のときは何も書かない。
するとランプは自分のタイムアウトで「不明」になる。判定が壊れたときと、マシンが固まったときとで、同じ表示になる。

例 ([`examples/check-systemd.sh`](examples/check-systemd.sh)): `systemctl is-system-running` の結果をパターンにする。

| systemd の状態 | 表示 |
|---|---|
| `running` | `ok` (緑) |
| `degraded` (失敗した unit がある。`systemctl --failed` で見られる) | `error` (赤) |
| `starting` / `initializing` | `busy` (青の呼吸) |
| `stopping` | `attention` (黄の点滅) |
| `maintenance` (rescue / emergency) | `maintenance` (青) |
| それ以外・`systemctl` が失敗 | 書かない (→「不明」) |

自分の判定を使うには、スクリプトを書いて unit の `ExecStart` を上書きする:

```sh
sudo systemctl edit usb-status-lamp
```

```ini
[Service]
ExecStart=
ExecStart=/usr/local/bin/usb-status-lamp run --interval 20 --check /usr/local/lib/usb-status-lamp/my-check.sh
```

サービスは権限のないユーザーで動き、`/dev` は hidraw だけ見える設定にしてある。判定スクリプトがほかの
デバイスや書き込みを必要とするなら、unit の制限 (`ProtectSystem=` など) も合わせて緩める。

`run` のほかの引数: `--brightness` / `--timeout` (ランプがつながるたびに設定し直す)、
`--exit-state` (止めるときに書くパターン。既定では何も書かず、ランプはタイムアウトで「不明」になる)。

## 安全のために

hidraw に書ける人は、ランプをブートローダーに切り替えてファームを入れ替えることもできる
(USB 機器のファームを差し替えられるということ)。udev ルールは専用のグループだけに書き込みを許している。
`MODE="0666"` にはしないこと。

## テスト

```sh
make test
```

実機も root も要らない。ファームのヘッダを読んで、パターンの表やレポートの並びがファームと合っているかも確かめる。
