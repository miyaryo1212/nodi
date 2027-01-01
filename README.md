# Nodi

A USB HID status lamp for mini-PC servers.

**English overview.** Nodi (Node + Indicator) is a status lamp the size of a nano receiver for the front USB-A port of a
mini PC server. It shows up as a vendor-defined USB HID device (no driver). The host writes a
colour, either one of 16 ANSI colours (2 bytes) or an RGB value (5 bytes), together with a
pattern and a brightness, and the lamp shows it on one RGB LED. If the host stops writing, for
example because the OS hangs, the lamp switches to a distinct "unknown" display by itself
instead of staying green. Everything is here: board (KiCad, the plug is the board edge), firmware
(CH552E, SDCC), Linux host side (Python CLI, udev rule, systemd unit) and a printable case
(OpenSCAD). Nodi itself is the board, the firmware and the protocol
([docs/protocol.md](docs/protocol.md)); you write the PC-side program that decides what to show,
and `host/` is a reference implementation for Linux. **This is a prototype: five boards have been
flashed and work on Linux, and one of them was also tried on Windows 11. Much is still unverified
([docs/verification.md](docs/verification.md)).** Before ordering anything, follow
[docs/prototype-checklist.md](docs/prototype-checklist.md) (what to check when ordering the assembled boards, then the plug unpowered, then first power).
The USB ID `1209:0001` is a test-only PID: fine for your own bench, not for anything you hand
out. Documentation is in Japanese.

---

Nodi (Node + Indicator) は、ミニ PC サーバーのフロントの USB-A に挿す、ナノレシーバーくらいの大きさのステータスランプ。
サーバーの状態を 1 個の LED の色で見られるようにする。

![基板 (表)](docs/img/board-render-top.png)

> **試作の段階です。** 5 枚の基板へファームを書き、Linux で光ることを確かめました。そのうち 1 枚は Windows 11 でも
> 読み書きできました (2027-01-02)。ケースは 1 枚目用を印刷しました。サスペンド中の電流の測定、窓の位置を直したふたの印刷などは
> これからです。
>
> - 作る前に: **[発注前と試作のチェックリスト](docs/prototype-checklist.md)** (実装つきで発注 → 届いたら通電前に端子を確かめる → 最初の通電)
> - 何を確かめて何を確かめていないか: [docs/verification.md](docs/verification.md)
> - USB の ID `1209:0001` は**試験専用**です。自分の机の上で使う分にはよいですが、人に配る前に専用の PID を取り、
>   サスペンド中の電流も測る必要があります (下の「今後」)

## どういうものか

**Nodi の本体は、基板・ファーム・プロトコルの仕様 ([docs/protocol.md](docs/protocol.md))。**
何を映すか・どう書くかを決める PC 側のプログラムは、使う人が自分の環境に合わせて作る。
[`host/`](host/) はその Linux 用の見本 (参照実装) で、そのまま使うこともできる。
自分で作るときは [ラッパーを作るときの要点](docs/protocol.md#ラッパーを作るときの要点)。

- **OS からはベンダー定義の USB HID (Usage Page 0xFF00)**。ドライバは要らない
- ホストが**色・光り方・明るさ**を書くと、そのとおりに光る。色の指定は 2 通りで、HID の Report ID で分ける:
  **ANSI 16 色** (Report `0x01`、1 バイト) と **フルカラー RGB** (Report `0x02`、4 バイト)。
  値はマイコンの RAM にあるだけで、電源を切れば消える
- **書き込みが途絶えると「不明」表示になる** (既定 60 秒)。OS が固まったときに緑のまま残らない
- 基板の端がそのまま USB-A プラグ。部品は 8 個 (CH552E、WS2812 系の RGB LED、USBLC6-2SC6 ほか)
- Linux 用の見本は Python 1 ファイル (標準ライブラリだけ) と udev ルールと systemd サービス

```
Mode 1 (Report ID 0x01):  [ Pattern 2 | Brightness 2 | Color 4 ]            例: 01 32 = 常時点灯・最大・緑
Mode 2 (Report ID 0x02):  [ Pattern 2 | Brightness 2 | 予約 4 ] [R] [G] [B]   例: 02 30 FF 80 00 = 常時点灯・最大・オレンジ
```

| 値 | Pattern (光り方) | Brightness (明るさ) |
|---|---|---|
| `00` | 常時点灯 | 標準 (上限の 25 %) |
| `01` | 低速点滅 | 低 (10 %) |
| `10` | ダブルフラッシュ | 高 (50 %) |
| `11` | 呼吸 | 最大 (100 %) |

ランプが自分で出す表示は 2 つ:

| 表示 | 意味 |
|---|---|
| **マゼンタ (紫) の低速点滅** | **不明**: タイムアウトの時間、ホストから書き込みが無い |
| 白の呼吸 | 起動直後: 電源が入ってから (または USB のリセット / 復帰から) まだ一度も書かれていない |

USB がサスペンドしているあいだ (ホストの電源が切れている) は消灯する。

**明るさの 4 段階は「明るさの上限」に対する割合**で、上限 (既定 128/255) はホストから変えられる。
LED の全開はフロントで見るには眩しいので、既定では半分を 100 % としている。夜だけ暗くするには
`nodi limit 40` のように上限を下げる (4 段階が一緒に暗くなる)。

レポートの形・ANSI のパレット (LED 用に調整した RGB の値)・Feature report は [docs/protocol.md](docs/protocol.md)。
パレット・明るさの割合・タイムアウト・「不明」と「起動直後」の見た目は
[`firmware/src/config.h`](firmware/src/config.h) の 1 か所にまとめてある。

## 大きさ

| | 幅 × 長さ × 厚さ |
|---|---|
| 基板 | 14 × 21 × 1.6 mm (差し込み部は幅 12 mm。裏当て板を貼って 2.2〜2.3 mm) |
| ケースに入れた全体 | 16.7 × 22.4 × 6.1 mm (ポートから出るのは 10.4 mm) |

## 構成

| 場所 | 中身 | ライセンス |
|---|---|---|
| [`hardware/`](hardware/) | KiCad 10 の回路図・基板、発注用ファイル ([`hardware/fab/`](hardware/fab/)) | CERN-OHL-P-2.0 |
| [`case/`](case/) | OpenSCAD のケースと STL ([`case/stl/`](case/stl/)) | CERN-OHL-P-2.0 |
| [`firmware/`](firmware/) | CH552E のファーム (SDCC) とホスト上で動くテスト | MIT |
| [`host/`](host/) | Linux 用の見本: CLI、udev ルール、systemd サービスの例 | MIT |
| [`docs/`](docs/) | プロトコル、ハードの説明、発注前と試作のチェックリスト、確認の記録、権利について調べた記録 | |

## 使う (Linux)

```sh
cd host
sudo make install                      # CLI・udev ルール・サービス用のユーザー・unit
sudo systemctl enable --now nodi
```

サービスは 20 秒ごとに判定スクリプトを動かし、その出力のとおりに書く。付属の例
([`host/examples/check-systemd.sh`](host/examples/check-systemd.sh)) は `systemctl is-system-running` を見て、
正常なら `ok` (緑)、失敗した unit があれば `error` (赤) にする。判定は自分のスクリプトに差し替えられる。

`ok` や `error` は**ホスト側のコマンドが持っているプリセット**で、ランプには色・光り方・明るさとして届く。手で操作するなら:

```sh
nodi set ok                                           # プリセット
nodi set ansi 2 --pattern breathe --brightness high   # ANSI の色番号で
nodi set rgb FF8000 --pattern double                  # 好きな色で
nodi presets                                          # プリセットの一覧
nodi status
nodi limit 40                                         # 明るさの上限 (夜は下げる、など)
nodi timeout 120
```

くわしくは [host/README.md](host/README.md)。

## 作る

0. **先に [docs/prototype-checklist.md](docs/prototype-checklist.md) を読む。** 発注のときに確かめることと、届いてから通電する前に確かめることがある
1. **基板**: [`hardware/fab/`](hardware/fab/) のガーバー・BOM・配置ファイルを JLCPCB に出す。
   板厚 **1.6 mm**・ENIG・Standard PCBA (D1 が Economic では載らないため) で、実装つきの 5 枚を一度に出す。届いたら通電する前に端子を確かめる。設定と注意は [docs/hardware.md](docs/hardware.md)
2. **ファーム**: `cd firmware && make && make flash`。未書き込みのチップは挿すだけで USB ブートローダーになる。
   手順は [firmware/README.md](firmware/README.md)
3. **ケース**: [`case/stl/`](case/stl/) のトレイ・ふた・裏当て板を Translucent PETG で印刷する。
   裏当て板は差し込み部の厚さを USB-A プラグに合わせるもので、必ず使う。[case/README.md](case/README.md)

## 開発

| 対象 | コマンド | 要るもの |
|---|---|---|
| ファーム | `make -C firmware` / `make -C firmware test` | SDCC 4.x、C コンパイラ |
| ホスト側 | `make -C host test` | Python 3.8 以上 |
| 基板 | `make -C hardware check` / `fab` / `docs` | docker (公式の `kicad/kicad:10.0` イメージ) か KiCad 10 |
| ケース | `make -C case` / `make -C case check` | OpenSCAD |

GitHub Actions ([`.github/workflows/ci.yml`](.github/workflows/ci.yml)) が同じものを走らせる。

## 今後

- **実機での確認** ([docs/verification.md](docs/verification.md) の「未確認」を順に)
- **USB の正式な PID (配布の前に必須)**: いまは [pid.codes](https://pid.codes/1209/0001/) の**試験専用の PID (1209:0001)** を使っている。
  これは一意ではなく、配布・販売する機器には使えない。人に渡すなら pid.codes に PID を申請する
  (OSS のハードなら無料、repo への PR で申請)。申請はまだしていない
- **サスペンド中の消費電流 (配布の前に必須)**: USB の規定は 2.5 mA 以下。いまは LED を消すだけでマイコンを止めないので、
  守れていない見込み。測って、止める処理を入れる
- マイコンのウォッチドッグ (ファームが止まったら再起動して「起動直後」表示に戻す)

## ライセンス

- ファーム ([`firmware/`](firmware/)) とホスト側 ([`host/`](host/)): [MIT](LICENSES/MIT.txt)
- 基板 ([`hardware/`](hardware/)) とケース ([`case/`](case/)): [CERN-OHL-P-2.0](LICENSES/CERN-OHL-P-2.0.txt)

各ファイルの先頭に SPDX の表記がある。くわしくは [LICENSE.md](LICENSE.md)。

blink(1) (ThingM) とは無関係で、名前・コード・回路・プロトコルのどれも使っていない。
公開の前に調べた範囲と結果は [docs/rights-check.md](docs/rights-check.md) (調べた範囲では該当する権利を見つけなかった、という記録で、保証ではない)。
