# ファームウェア (CH552E)

SDCC で作る、約 5 KB のファーム。5 枚の基板で、書き込みと基本の動作を
Linux で確かめた (1 枚は Windows 11 でも)。残りは [../docs/verification.md](../docs/verification.md)。

```sh
make            # build/nodi.{ihx,hex,bin}
make test       # ホスト上のテスト (C コンパイラが要る。実機は要らない)
make flash      # wchisp で書く (ブートローダーに入っていること)
make flash-ch55xtool
```

要るもの: [SDCC](https://sdcc.sourceforge.net/) 4.x (`sdcc`, `packihx`, `sdobjcopy`)、`make`、テスト用に `cc`。
書き込みには [wchisp](https://github.com/ch32-rs/wchisp) か [ch55xtool](https://github.com/MarsTechHAN/ch552tool)。

## 変えたくなるところ

すべて [`src/config.h`](src/config.h) にある。

| 何を | どこ |
|---|---|
| ANSI 16 色の RGB の値 (LED 用に調整したパレット) | `ANSI_PALETTE` |
| 明るさの上限の既定値 (128/255) | `DEFAULT_LIMIT` |
| 明るさ 4 段階の割合 (25 / 10 / 50 / 100 %) | `BRIGHTNESS_SHARES` |
| タイムアウトの既定値 (60 秒) | `DEFAULT_TIMEOUT_S` |
| 「不明」の見た目 (マゼンタの低速点滅) | `STATE_UNKNOWN` |
| 「起動直後」の見た目 (白の呼吸) | `STATE_BOOT` |
| 点滅・ダブルフラッシュ・呼吸の周期 | `BLINK_PERIOD` ほか |
| USB の VID/PID と文字列 | `USB_VID` ほか |

レポートの形 (Report ID、ビットの位置、Feature report の並び) は [`src/protocol.h`](src/protocol.h) で、
ホストとの約束なので、変えるときは [`../docs/protocol.md`](../docs/protocol.md) と
[`../host/nodi.py`](../host/nodi.py) も一緒に変える (ずれるとホスト側のテストが落ちる)。
`ok` / `error` のような名前はファームには無く、ホスト側のプリセット。

## 構成

| ファイル | 中身 |
|---|---|
| `src/main.c` | 起動、10 ms の刻み、USB から来たものを状態に渡す、LED を送る、ブートローダーへの切り替え |
| `src/lamp.c` | 状態の論理 (ハードに触らない。ホスト上でテストする) |
| `src/usb.c` | USB デバイス: 列挙と HID のレポート (EP0 の制御転送だけ)。Report ID と長さを見て、使えない書き込みを数える |
| `src/usb_desc.h` | ディスクリプタ |
| `src/ws2812.c` | LED (WS2812 系) へ 24 ビットを途切れなく送る (16 MHz 用のアセンブリ) |
| `tools/ws2812_timing.py` | その波形を、ビルドで出たリスティングから計算して LED の制限と照合する (`make` のたびに実行) |
| `tools/stack_depth.py` | スタックの最大深さを、生成されたアセンブリから見積もる (`make` のたびに表示) |
| `src/stack.c` | スタックをいちばん深く使った量を数える (起動時に空きを 0xA5 で埋め、メインループで少しずつ走査する) |
| `src/ch552.h` | レジスタの定義 (データシートから書いた。使うものだけ) |
| `src/protocol.h` | Report ID とレポートの並び ([../docs/protocol.md](../docs/protocol.md)) |
| `tests/` | `test_lamp` (状態)、`test_desc` (ディスクリプタ)、`test_usb` (制御転送。レジスタは `tests/mock/ch552.h` の変数)、`test_stack` (スタックの計測。内部 RAM とスタックポインタはテストが用意する) |

動き方: クロックは内蔵の発振器から 16 MHz。USB の割り込みは受け取った値を変数に置くだけで、
メインループが割り込みを止めて取り出し、状態に反映する。LED は 10 ms ごとに色を計算し、変わったとき
(と 1 秒ごと) に送る。送っている 33 µs は割り込みを止める。

**内部 RAM が少ない** (直接アドレスできるのは 120 バイトで、全モジュールの変数が入る)。毎回は触らない変数は
`__idata` (上半分) に置いてある。`make` の最後に出る `Stack starts at ...` がスタックに残っている量で、
変数を足して `Could not get ... bytes in internal RAM` でリンクできなくなったら、同じように `__idata` へ移す。

## スタックの余裕を見る

スタックは変数の後ろから 0xFF 番地までで、いまは 125 バイトある。`make` の最後に、生成されたコードから見積もった
最大の深さが出る (いまは約 39 バイト: メインの最深 15 + USB 割り込み 24)。実際にどこまで使ったかは、動かしてから PC で読める:

```sh
nodi status
# ...
# stack:            42/125 bytes
```

左が、電源を入れてからいちばん深く使ったときの量 (USB の割り込みが使った分も入る)、右が総量。
**左の値は下限**で、まだ起きていない最悪の重なり (いちばん深い呼び出しの最中に割り込みが入る、など) は入らない。
見積もりと合わせて見る。残りが 16 バイトを切ると
`(LOW ...)` と出る。仕組みと限界は [`src/stack.c`](src/stack.c) の先頭と [../docs/protocol.md](../docs/protocol.md)。
ファームを変えたら (とくに関数の呼び出しを深くしたり、割り込みの中の処理を増やしたりしたら)、列挙・書き込み・`status` を
ひととおり動かしたあとでこの値を見る。

## 書き込み

CH552 は出荷時から USB ブートローダーを持っていて、書き込み器は要らない。

1. **未書き込みのチップ**: 挿すだけでブートローダーになる (`lsusb` で `4348:55e0`)。そのまま `make flash`。
   空のチップは約 9.3 秒ごとにリセットして、切断と再列挙を繰り返す (正常)。書き込みはその合間に始める必要があるので、
   失敗するときは書けるまで繰り返す: `until sudo wchisp flash build/nodi.bin; do sleep 0.3; done`
   複数枚に書くときは、**`wchisp probe` をはさまず、1 枚ずつ書く**とよい。複数枚を同時に挿して probe の直後に
   書こうとしたときは、ブートローダーが次にリセットするまでタイムアウトが続いた。probe せずに 1 枚ずつなら 1 回で書けた
   (1 回の観察で、原因は分かっていない)
2. **書き込み済みで、ファームが動いている**: `nodi bootloader` でブートローダーに切り替えてから `make flash`
3. **ファームが動かない**: 基板の `BOOT` のパッド (JP1) をピンセットなどでつないだまま挿す。延長ケーブルの先でやると楽

root でなく書くには `4348:55e0` 用の udev ルールが要る (wchisp の README を参照)。

## 注意

- VID/PID は pid.codes の**テスト用** (1209:0001)。配る機器には使えない ([../README.md](../README.md) の「今後」)
- ホストに書ける人は、ブートローダーに切り替えてファームを入れ替えることもできる。
  hidraw を誰でも書けるようにはしないこと ([../host/README.md](../host/README.md))
