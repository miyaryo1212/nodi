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

### 外す

```sh
sudo make uninstall
```

これは次のことをする:

1. サービスを止めて無効にする (`systemctl disable --now usb-status-lamp`)
2. `make install` が置いた 5 つのファイル (上の表) **だけ**を消す。同じディレクトリにある自分のファイルには触らない
   (`/usr/local/lib/usb-status-lamp/` は、空になったときだけ消す)
3. systemd と udev に読み直させる

残るもの (要らなければ手で消す): サービス用のユーザーとグループ (`sudo userdel usb-status-lamp`)、
`systemctl edit` で作った上書き (`/etc/systemd/system/usb-status-lamp.service.d/`)、自分の判定スクリプト。

`make` を使わずに外すなら、`sudo systemctl disable --now usb-status-lamp` のあと、上の表の 5 つのファイルを消して
`sudo systemctl daemon-reload && sudo udevadm control --reload`。

## コマンド

```sh
usb-status-lamp list                 # つながっているランプの hidraw
usb-status-lamp set ok               # プリセット
usb-status-lamp set ansi 2 --pattern breathe --brightness high   # ANSI 16 色 (Report 0x01)
usb-status-lamp set rgb FF8000 --pattern double                  # フルカラー (Report 0x02)
usb-status-lamp off
usb-status-lamp presets              # プリセットの一覧
usb-status-lamp colors               # ANSI の色番号と名前
usb-status-lamp status               # いまの表示、最後に書いた値、明るさの上限、タイムアウト、無視された書き込み
usb-status-lamp limit 64             # 明るさの上限 0..255 (電源を入れ直すと既定の 128 に戻る)
usb-status-lamp timeout 120          # 秒。0 で「不明」表示を止める
usb-status-lamp bootloader           # ファームの書き換え用に USB ブートローダーへ
usb-status-lamp run --check CMD      # 常駐: CMD を定期的に動かして、その出力のとおりに書く
```

デバイスは VID:PID と製品名で探す。**ランプが 2 台以上つながっているときは、どれを使うか指定しないとエラーになる**
(黙って 1 台目を選ぶことはしない)。指定は `-d /dev/hidrawN` か環境変数 `USB_STATUS_LAMP_DEVICE`。
`usb-status-lamp list` で一覧が出る。1 台だけなら udev ルールが作る `/dev/usb-status-lamp` も使える
(2 台以上あると、この名前は最後に見つかった 1 台を指す)。

**`set` で書いた表示は、書き続けないとタイムアウト (既定 60 秒) で「不明」に変わる。**
手で試すだけなら `usb-status-lamp timeout 0` で止められる。

### `set` の書き方

| 書き方 | 意味 |
|---|---|
| `set ok` | プリセット (下の表) |
| `set ansi 2` / `set ansi green` / `set green` | ANSI の色。番号 0〜15 か名前 (`bright-red` など。`colors` で一覧) |
| `set rgb FF8000` / `set rgb 255,128,0` | 好きな色 |
| `--pattern` (`-p`) | `solid` 常時点灯 / `blink` 低速点滅 / `double` ダブルフラッシュ / `breathe` 呼吸 |
| `--brightness` (`-b`) | `standard` 25 % / `low` 10 % / `high` 50 % / `max` 100 % (明るさの上限に対して) |

光り方と明るさは、オプションの代わりに後ろに単語で並べてもよい (`set error blink`、`set ansi 2 breathe high`)。
プリセットに付けると、その部分だけ置き換わる (`set ok --brightness low`)。省略すると常時点灯・標準。

### プリセット

`ok` や `error` は**このコマンドの中の名前**で、ランプは知らない。ランプには色・光り方・明るさとして届く。
変えたいときは [`usb_status_lamp.py`](usb_status_lamp.py) の `PRESETS` を直す (ファームは書き換えなくてよい)。

| 名前 | 色 (ANSI) | 光り方 | 明るさ | 送るレポート | 用途 |
|---|---|---|---|---|---|
| `off` | 0 black | 常時点灯 | 標準 | `01 00` | 消灯 |
| `ok` | 2 green | 常時点灯 | 標準 | `01 02` | 正常 |
| `maintenance` | 4 blue | 常時点灯 | 標準 | `01 04` | メンテナンス中 |
| `warning` | 3 yellow | 常時点灯 | 標準 | `01 03` | 注意 |
| `error` | 1 red | 常時点灯 | 標準 | `01 01` | 異常 |
| `critical` | 1 red | ダブルフラッシュ | 最大 | `01 B1` | 重大 |
| `attention` | 3 yellow | 低速点滅 | 標準 | `01 43` | 要対応 |
| `busy` | 4 blue | 呼吸 | 標準 | `01 C4` | 更新・バックアップ中 |
| `standby` | 2 green | 呼吸 | 標準 | `01 C2` | 待機 |

### 明るさ

`--brightness` の 4 段階は**明るさの上限**に対する割合。上限は `usb-status-lamp limit N` (0〜255、既定 128) で変える。
全体を暗くしたいとき (夜など) は上限を下げると、4 段階が一緒に暗くなる。たとえば cron や systemd timer で:

```sh
usb-status-lamp limit 30     # 夜
usb-status-lamp limit 128    # 朝
```

上限はランプの電源を入れ直すと既定に戻る。常駐させるなら `run --limit N` で、つながるたびに設定し直す。

## 判定を差し替える

`run` は `--interval` 秒 (既定 20) ごとに `--check` のコマンドを動かす。決まりは 1 つだけ:

> **1 行目に、`set` の引数と同じ書き方で表示を出して、0 で終わる。**
> (例: `ok`、`error blink`、`ansi 2 --pattern breathe`、`rgb FF8000 --brightness high`)

それ以外 (0 以外で終わる、何も出さない、読めない行、10 秒で終わらない) のときは何も書かない。
するとランプは自分のタイムアウトで「不明」になる。判定が壊れたときと、マシンが固まったときとで、同じ表示になる。

例 ([`examples/check-systemd.sh`](examples/check-systemd.sh)): `systemctl is-system-running` の結果をプリセットにする。

| systemd の状態 | 表示 |
|---|---|
| `running` | `ok` (緑) |
| `degraded` (失敗した unit がある。`systemctl --failed` で見られる) | `error` (赤) |
| `starting` / `initializing` | `busy` (青の呼吸) |
| `stopping` | `attention` (黄の低速点滅) |
| `maintenance` (rescue / emergency) | `maintenance` (青) |
| それ以外・`systemctl` が失敗 | 書かない (→「不明」) |

自分の判定を使うには、スクリプトを**インストール先の外** (たとえば `/etc/usb-status-lamp/`) に置いて、
unit の `ExecStart` を上書きする:

```sh
sudo install -D -m 0755 my-check.sh /etc/usb-status-lamp/my-check.sh
sudo systemctl edit usb-status-lamp
```

```ini
[Service]
ExecStart=
ExecStart=/usr/local/bin/usb-status-lamp run --interval 20 --check /etc/usb-status-lamp/my-check.sh
```

`/usr/local/lib/usb-status-lamp/` は付属の例の置き場所なので、自分のスクリプトはそこに置かない
(`make uninstall` は自分のファイルを消さないが、付属の例は `make install` のたびに上書きされる)。

サービスは権限のないユーザー `usb-status-lamp` で動く。unit の `DevicePolicy=closed` と `DeviceAllow=char-hidraw rw`
は、デバイスのうち **hidraw という種類全体** (ランプ以外の HID 機器の hidraw も含む) への道を開けているだけで、
ランプ 1 台に絞ってはいない。実際に開けるのがランプだけなのは、ファイルの権限による: udev ルールがランプの hidraw を
`usb-status-lamp` グループに渡し、ほかの hidraw は root のものだから。このユーザーをほかのグループに入れたり、
ほかの hidraw の権限を緩めたりすると、その分も見えるようになる。
判定スクリプトがほかのデバイスや書き込みを必要とするなら、unit の制限 (`ProtectSystem=` など) も合わせて緩める。

`run` のほかの引数: `--limit` / `--timeout` (ランプがつながるたびに設定し直す)、
`--exit-state` (止めるときに書く表示。`set` と同じ書き方。既定では何も書かず、ランプはタイムアウトで「不明」になる)。

## 安全のために

hidraw に書ける人は、ランプをブートローダーに切り替えてファームを入れ替えることもできる
(USB 機器のファームを差し替えられるということ)。udev ルールは専用のグループだけに書き込みを許している。
`MODE="0666"` にはしないこと。

## テスト

```sh
make test
```

実機も root も要らない。ファームのヘッダを読んで、Report ID・レポートの並び・光り方と明るさの値・ANSI の色の名前が
ファームと合っているかも確かめる。
