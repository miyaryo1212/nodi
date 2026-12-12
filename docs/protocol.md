# プロトコル (USB HID)

ホストから見た usb-status-lamp。ファームでの定義は [`firmware/src/protocol.h`](../firmware/src/protocol.h)
(レポートの形) と [`firmware/src/config.h`](../firmware/src/config.h) (パレットや既定値)、
ホスト側の実装は [`host/usb_status_lamp.py`](../host/usb_status_lamp.py)。

**プロトコルの版は 3。** 色の指定のしかたが 2 つあり、HID の Report ID で分ける。
(版 1 と 2 は公開前の試作で、Report ID が無かった。互換性は無い。)

## デバイス

| | |
|---|---|
| VID:PID | `1209:0001` ([pid.codes](https://pid.codes/1209/0001/) の**テスト用**。一意ではない) |
| 文字列 | Manufacturer `usb-status-lamp` / Product `USB Status Lamp` |
| クラス | HID、Usage Page `0xFF00` (ベンダー定義)、アプリケーションコレクション 1 つ |
| エンドポイント | EP0 (制御、パケット 16 バイト) と EP1 IN (割り込み。HID に必須なので置いてあるだけで、いつも NAK) |
| レポート | 下の 3 つ。Input は無い |

テスト用 PID はほかの試作品も使うので、ホスト側は VID:PID に加えて Product の文字列も見て判別する。

## レポートの一覧

| Report ID | 種類 | 長さ (ID を含む) | 中身 |
|---|---|---|---|
| `0x01` | Output | 2 バイト | **Mode 1**: ANSI 16 色 |
| `0x02` | Output | 5 バイト | **Mode 2**: フルカラー RGB |
| `0x03` | Feature | 14 バイト | 状態の読み出しと設定 |

Report ID を使う HID では、**どのレポートも先頭の 1 バイトが Report ID** になる (USB の上でも、Linux の hidraw でも、
Windows の API でも同じ)。下の表では、その ID のバイトを「ID」、続くバイトを Byte 0, 1, … と数える。

## 制御フィールド (両モード共通)

ID の次のバイト (Byte 0) の上位 4 ビット。位置も意味も Mode 1 と Mode 2 で同じ。

```
Byte 0:  bit 7 6 | 5 4        | 3 2 1 0
         Pattern | Brightness | Mode 1: 色   Mode 2: 予約
```

| 値 | Pattern (光り方) | Brightness (明るさ) |
|---|---|---|
| `00` | 常時点灯 | 標準 (上限の 25 %) |
| `01` | 低速点滅 (1 Hz、0.5 秒点灯 / 0.5 秒消灯) | 低 (10 %) |
| `10` | ダブルフラッシュ (1 秒ごとに、80 ms の点灯を 120 ms あけて 2 回) | 高 (50 %) |
| `11` | 呼吸 (約 5 秒周期。いちばん暗いところでも消えない) | 最大 (100 %) |

**明るさは「明るさの上限」に対する割合。** 上限は Feature report で読み書きする 0〜255 の値で、既定は 128
(LED の全開の半分)。WS2812B の全開はマシンのフロントで見るには眩しすぎるので、100 % をそのまま全開にはしていない。
既定の上限だと LED の出力は 標準 32 / 低 13 / 高 64 / 最大 128 (255 が全開)。
上限を変えると 4 段階が一緒に動くので、夜だけ全体を暗くする、といった使い方ができる。

## Mode 1 — ANSI 16 色 (Report ID `0x01`)

```
ID      0x01
Byte 0  bit 7-6 = Pattern、bit 5-4 = Brightness、bit 3-0 = Color (ANSI の色番号 0〜15)
```

例: `01 32` = 常時点灯・最大・緑 (ANSI 2)。`01 02` = 常時点灯・標準・緑。`01 45` = 低速点滅・標準・マゼンタ。

### パレット

ANSI の色番号に対する RGB の値は、ファームの 1 か所 (`config.h` の `ANSI_PALETTE`) にある。
**端末の RGB 値そのままではなく、LED 用に調整してある。** 理由は 2 つ:

- 端末の「明るい色」(8〜15) は、ふつうの色 (0〜7) との違いがほぼ明るさだけ。ここでは明るさは Brightness のビットの役目なので、
  同じにすると役割がかぶる。そこで 8〜15 には、LED 1 個を半透明の樹脂ごしに見ても区別できる、別の色合いを割り当てた
- LED の 3 色を同じ値で光らせても、見た目は端末の色にならない (黄は緑がかり、白は青白い)

| 番号 | ANSI の名前 | R, G, B | LED での色合い |
|---|---|---|---|
| 0 | black | 0, 0, 0 | **消灯** |
| 1 | red | 255, 0, 0 | 赤 |
| 2 | green | 0, 255, 0 | 緑 |
| 3 | yellow | 255, 110, 0 | 琥珀 (アンバー) |
| 4 | blue | 0, 0, 255 | 青 |
| 5 | magenta | 170, 0, 255 | 紫 |
| 6 | cyan | 0, 255, 255 | シアン |
| 7 | white | 255, 220, 180 | やわらかい白 |
| 8 | bright black | 70, 70, 70 | 薄い白 |
| 9 | bright red | 255, 80, 70 | サーモン |
| 10 | bright green | 120, 255, 120 | ミント |
| 11 | bright yellow | 255, 190, 0 | 黄 |
| 12 | bright blue | 90, 140, 255 | 水色 |
| 13 | bright magenta | 255, 60, 180 | ピンク |
| 14 | bright cyan | 140, 255, 255 | 淡いアクア |
| 15 | bright white | 255, 255, 255 | 青白い白 |

この値は机上で決めた出発点で、**実物の LED で見て調整する前提** ([verification.md](verification.md))。
いまのファームがどの値を使っているかは、Mode 1 で書いたあと Feature report の R, G, B で読める。

## Mode 2 — フルカラー RGB (Report ID `0x02`)

```
ID      0x02
Byte 0  bit 7-6 = Pattern、bit 5-4 = Brightness、bit 3-0 = 予約 (0 を書く。ランプは無視する)
Byte 1  R
Byte 2  G
Byte 3  B     (各 8 ビット)
```

例: `02 30 FF 80 00` = 常時点灯・最大・オレンジ。

RGB の値にも明るさ (上限 × 割合) が掛かる。`00 00 00` (黒) はどの光り方でも消灯。
黒でない色は、いちばん暗い設定でも消灯に丸めない (いちばん強い色を最小で点ける)。

## 書き込みの扱い

- **書くこと自体が「ホストは生きている」という合図になる。** 値が変わらなくても定期的に書き直す (付属のサービスは 20 秒ごと)。
  Mode 1 と Mode 2 のどちらの書き込みも数える
- **同じ値を書き直しても、点滅や呼吸の位相は乱れない。** 表示が変わる書き込み (色・光り方・明るさのどれかが違う) のときだけ、
  光り方が最初から (点灯から) 始まる。Mode 1 と Mode 2 で同じ光を指定した場合も「同じ」とみなす
- **使えない Output report は無視する。** 表示もタイムアウトの時計も変えず、Feature report に記録するだけ:
  - 知らない Report ID (`0x01`・`0x02` 以外)
  - そのレポートに必要な長さに足りないもの
  - リクエストの Report ID とデータの先頭の Report ID が食い違うもの
- **長すぎる分は無視する** (レポートとしては受け取る)。ホストによっては、どの Output report もいちばん長いレポートの長さに
  そろえて送るため。ただし 1 パケット (16 バイト) を超える書き込みは受け取れないので、USB の上で拒否 (STALL) して、無視した数に入れる
- Output report は EP0 の SET_REPORT で届く (割り込み OUT エンドポイントは無い)

## ランプが自分で出す表示

| 表示 | いつ | 既定 |
|---|---|---|
| **不明** | 最後に受け付けた書き込みからタイムアウト (既定 60 秒) が過ぎた | マゼンタ (5) の低速点滅・標準 = Mode 1 の `0x45` 相当 |
| **起動直後** | 電源が入った直後・USB のバスリセットの後・サスペンドからの復帰の後、最初の書き込みまで | 白 (7) の呼吸・標準 = `0xC7` 相当 |
| 消灯 | USB がサスペンドしている (ホストの電源が切れている・スリープしている) | |

- 「不明」は、次に書かれるとその表示に戻る。タイムアウトを 0 にすると出なくなる
- 「起動直後」のあいだもタイマーは動いていて、タイムアウトまで誰も書かなければ「不明」になる
- どちらの見た目もファームの 1 か所 (`config.h` の `STATE_UNKNOWN` / `STATE_BOOT`) で変えられる
- **ホストが同じ見た目を書くこともできる**ので、見た目だけでは区別できない。どちらなのかは Feature report の flags で分かる
  (ランプが自分で出しているときだけ bit0 / bit1 が立つ)

## Feature report (Report ID `0x03`)

ID を含めて 14 バイト。「読」はホストが読む値、「書」はホストが書いたときの扱い。

| | 名前 | 読 | 書 |
|---|---|---|---|
| ID | | `0x03` | `0x03` |
| Byte 0 | protocol | プロトコルの版 (3) | 無視 |
| Byte 1 | flags | 下の表 | 無視 |
| Byte 2 | ignored | 無視した Output report の数 (電源投入・バスリセットから。255 で止まる) | 無視 |
| Byte 3 | mode | 最後に受け付けた Output report の Report ID (1 か 2。まだ無ければ 0) | 無視 |
| Byte 4 | last | そのレポートの Byte 0 (Mode 2 では予約ビットを 0 にした値) | 無視 |
| Byte 5〜7 | R, G, B | その色。Mode 2 なら書かれた値、Mode 1 ならパレットの値 | 無視 |
| Byte 8 | limit | 明るさの上限 0〜255 (既定 128) | **設定** |
| Byte 9, 10 | timeout | タイムアウトの秒数、リトルエンディアン (既定 60、0 = 無効) | **設定** |
| Byte 11, 12 | command | 0, 0 | 下記 |

| flags | 意味 |
|---|---|
| bit0 | タイムアウトした。「不明」を表示している |
| bit1 | まだ一度も書かれていない。「起動直後」を表示している (bit0 も立っていれば「不明」) |
| bit2 | いちばん最近の Output report は無視された (次に受け付けた書き込みで消える) |

- 設定は揮発性。電源を入れ直すと既定値に戻る (バスリセットでは戻らない)
- 書くときは limit と timeout をまとめて書くことになる。片方だけ変えたいときは、読んでから書く。
  Byte 10 まで (ID を含めて 12 バイト) あれば設定として受け付ける
- **ブートローダーへの切り替え**: Byte 11 = `0xB0` かつ Byte 12 = `0x07` の Feature report を書くと、
  ランプは USB から外れて CH552 内蔵の USB ブートローダーに入る (ファームの書き換え用)。
  読み出した Feature report はここが必ず 0, 0 なので、読んで書き戻すだけでは起きない

## Report ID を使うことで決まったこと

- HID の決まりで、Report ID を 1 つでも使うと**すべてのレポートに ID が要る**。そのため Feature report に `0x03` を割り当てた
- Feature report が ID を含めて 14 バイトになり、8 バイトのパケットに収まらないので、EP0 のパケット長を 16 バイトにした
  (Full Speed の機器に許されている大きさ)
- レポート記述子は「ID ごとに、ただのバイト列」という素直な形にしてある。Linux の hidraw、Windows の
  `HidD_SetOutputReport` / `HidD_GetFeature` / `HidD_SetFeature`、hidapi のどれでも、
  先頭に Report ID を置いたバッファを渡すだけで使える

## 使い方の例

### Linux の hidraw

```python
import fcntl, os
fd = os.open("/dev/usb-status-lamp", os.O_RDWR)

os.write(fd, bytes([0x01, 0x32]))                    # Mode 1: 常時点灯・最大・緑
os.write(fd, bytes([0x02, 0x30, 0xFF, 0x80, 0x00]))  # Mode 2: 常時点灯・最大・オレンジ

HIDIOCGFEATURE = lambda n: 0xC0004807 | (n << 16)
buf = bytearray(14)
buf[0] = 0x03                                        # 読みたい Report ID
fcntl.ioctl(fd, HIDIOCGFEATURE(14), buf)             # buf = 03 03 flags ...
```

### Windows

`CreateFile` で開いた HID のハンドルに対して、先頭に Report ID を置いたバッファを渡す。
`HidD_SetOutputReport(handle, {0x01, 0x32}, 2)`、`HidD_GetFeature(handle, buf, 14)` (`buf[0] = 0x03`)。
`WriteFile` を使う場合は、バッファを `HIDP_CAPS.OutputReportByteLength` (= 5) バイトにする決まりなので、
Mode 1 でも 5 バイトにして余りを 0 で埋める (ランプは余りを無視する)。**Windows では未確認。**

## 互換性

- Pattern と Brightness の 4 つの値、パレットの番号、Feature report の並びは変えない (変えるなら `protocol` の値を上げる)
- パレットの RGB の値、「不明」「起動直後」の見た目、周期の細かい数字はファームの調整の範囲で、版は上げない
- 「ok」「error」のような名前はプロトコルには無い。ホスト側のコマンドが持っているプリセット ([host/README.md](../host/README.md))
