# ファームウェア (CH552E)

SDCC で作る、約 3 KB のファーム。**実機ではまだ動かしていない** ([../docs/verification.md](../docs/verification.md))。

```sh
make            # build/usb-status-lamp.{ihx,hex,bin}
make test       # ホスト上のテスト (C コンパイラが要る。実機は要らない)
make flash      # wchisp で書く (ブートローダーに入っていること)
make flash-ch55xtool
```

要るもの: [SDCC](https://sdcc.sourceforge.net/) 4.x (`sdcc`, `packihx`, `sdobjcopy`)、`make`、テスト用に `cc`。
書き込みには [wchisp](https://github.com/ch32-rs/wchisp) か [ch55xtool](https://github.com/MarsTechHAN/ch552tool)。

## 変えたくなるところ

パターンの表 (番号 → 色と光り方)、既定の明るさ (32/255) とタイムアウト (60 秒)、「不明」と「起動直後」に使う番号、
USB の VID/PID と文字列はすべて [`src/config.h`](src/config.h) にある。

パターンを増やすには `PATTERN_TABLE` に 1 行足す。ほかは触らなくてよい:

```c
PATTERN(0x09, backup_failed, ORANGE, BLINK)   /* 番号, 名前, 色 (COLOR_*), 光り方 (MODE_*) */
```

表を変えたら [`../host/usb_status_lamp.py`](../host/usb_status_lamp.py) の `PATTERNS` も合わせる (ずれるとホスト側のテストが落ちる)。
0〜4 (消灯・緑・青・黄・赤の点灯) と 0xFE / 0xFF (起動直後・不明) はテストが見張っている。

## 構成

| ファイル | 中身 |
|---|---|
| `src/main.c` | 起動、10 ms の刻み、USB から来たものを状態に渡す、LED を送る、ブートローダーへの切り替え |
| `src/lamp.c` | 状態の論理 (ハードに触らない。ホスト上でテストする) |
| `src/usb.c` | USB デバイス: 列挙と HID のレポート (EP0 の制御転送だけ) |
| `src/usb_desc.h` | ディスクリプタ |
| `src/ws2812.c` | WS2812B へ 24 ビット送る (16 MHz 用のアセンブリ) |
| `src/ch552.h` | レジスタの定義 (データシートから書いた。使うものだけ) |
| `src/protocol.h` | レポートの並び ([../docs/protocol.md](../docs/protocol.md)) |
| `tests/` | `test_lamp` (状態)、`test_desc` (ディスクリプタ)、`test_usb` (制御転送。レジスタは `tests/mock/ch552.h` の変数) |

動き方: クロックは内蔵の発振器から 16 MHz。USB の割り込みは受け取った値を変数に置くだけで、
メインループが割り込みを止めて取り出し、状態に反映する。LED は 10 ms ごとに色を計算し、変わったとき
(と 1 秒ごと) に送る。送っている約 35 µs は割り込みを止める。

## 書き込み

CH552 は出荷時から USB ブートローダーを持っていて、書き込み器は要らない。

1. **未書き込みのチップ**: 挿すだけでブートローダーになる (`lsusb` で `4348:55e0`)。そのまま `make flash`
2. **書き込み済みで、ファームが動いている**: `usb-status-lamp bootloader` でブートローダーに切り替えてから `make flash`
3. **ファームが動かない**: 基板の `BOOT` のパッド (JP1) をピンセットなどでつないだまま挿す。延長ケーブルの先でやると楽

root でなく書くには `4348:55e0` 用の udev ルールが要る (wchisp の README を参照)。

## 注意

- VID/PID は pid.codes の**テスト用** (1209:0001)。配る機器には使えない ([../README.md](../README.md) の「今後」)
- ホストに書ける人は、ブートローダーに切り替えてファームを入れ替えることもできる。
  hidraw を誰でも書けるようにはしないこと ([../host/README.md](../host/README.md))
