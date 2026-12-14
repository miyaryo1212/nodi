# blink(1) の権利について調べた記録 (2026-12-13)

**English summary:** Before publishing, we looked, on the web only, for rights of ThingM in its
blink(1) USB status light that this project might touch. This file records what the design is
based on, what was searched and how far, and what turned up. **In this search we found no right
that this project appears to infringe.** That is a statement about a limited search, not a legal
opinion and not a clearance.

公開の前に、同じ種類の製品でいちばん知られている blink(1) (ThingM) について、この project が触れそうな権利を
web で調べた。これはその記録で、**法律の専門家による確認ではなく、「問題が無い」という保証でもない。**

## 結論

**今回の検索では、この project が該当しそうな権利を見つけなかった。**

言えるのはここまでである。調べた対象と範囲は下に書いたとおりで、範囲の外 (下の「調べていないこと」) については何も分かっていない。

## この設計が何にもとづいているか

独立して設計したと言う根拠は次のとおり。経過は git の履歴に残っている。

| 部分 | もとにしたもの |
|---|---|
| 回路 | 各部品のデータシート (WCH CH552、ST USBLC6-2、XINGLIGHT XL-2020RGBC / Worldsemi WS2812B-2020)。部品の選定と接続は依頼者の仕様から決めた |
| 基板 | KiCad の標準ライブラリ、自作のフットプリント。端子の横の並びは、一般に出回っている基板端 USB-A プラグのフットプリント (SparkFun 由来のもの) の座標と見比べただけで、写してはいない |
| ファーム | CH552 のデータシートのレジスタ記述から新しく書いた。USB と HID の規格書の範囲の処理だけ |
| プロトコル | 依頼者が決めた仕様 (Report ID で分ける ANSI 16 色と RGB、光り方と明るさのビット、Feature report)。blink(1) のプロトコルは参照していない |
| ケース | OpenSCAD で新しく書いた |
| 名前・ID | 名前は `Nodi` (Node + Indicator)。USB の VID/PID は pid.codes の試験用 (ThingM の VID 0x27B8 は使っていない) |

blink(1) について読んだのは、その repo の README のライセンスの段落と LICENSE.txt、公式サイトの法的表示のページだけである
(ライセンスと商標の表示を知るため)。コード・回路図・基板・ケース・プロトコルの文書は開いていない。

## 調べた対象と範囲

すべて 2026-12-13 に、web で、機械的に引ける範囲で行った。

| 観点 | 引いたもの | 引き方 |
|---|---|---|
| ライセンス | GitHub の `todbot/blink1` の LICENSE.txt、README のライセンスの段落、repo のライセンス情報。OSHWA の認証ページ US000051 | GitHub の API と web の取得 |
| 商標 | ThingM の Legal & Credits ページ。web 検索 3 回: `blink(1) ThingM trademark registered USPTO "blink(1)"`、`"ThingM" trademark "BLINK(1)" OR "BLINKM" serial number …`、`"ThingM" "blink(1)" trademark registration number …` | web 検索と web の取得 |
| 特許 | Google Patents の検索 2 回: 名義人 `ThingM`、発明者 `Tod E. Kurt` / `Tod Kurt`。web 検索 2 回: `ThingM blink(1) patent USB notification light patent`、`patents assignee "ThingM" OR inventor "Tod E. Kurt" LED USB`。見つかった 1 件の Google Patents のページ | Google Patents の検索と web の取得 |

## 見つかったこと

| 観点 | 見つかったこと | この project との関係 |
|---|---|---|
| ライセンス | blink(1) の repo は CC BY-SA で公開されている。**README は 3.0、LICENSE.txt は 4.0** と書いてあり、食い違っている。OSHWA の認証は 2016-10-04 付け | どちらの版でも、条件が及ぶのは blink(1) の著作物とその派生物。この project はそれらを写しても改変してもいない (上の表) |
| 商標 | repo の README と LICENSE.txt に「'blink(1)' is a trademark of ThingM Corporation」という表示がある。ThingM の法的表示のページが「登録商標」としているのは「THINGM」とそのロゴ。「blink(1)」の登録の記録は、web 検索では出てこなかった | 名前・ロゴを製品名・repo 名・USB の文字列に使っていない。名前が出てくるのは、この文書と、README の「無関係である」という注記だけ |
| 特許 | Google Patents で名義人 ThingM として出たのは 1 件: US8604908B1「Article storage system with closely-coupled, article-specific display」(RFID と表示つきの収納棚、2008 年出願、2013 年登録)。同ページの法的状態の欄に、**維持費の未納による失効が 2018-01-08 付けで記録されている**。発明者名での検索は 0 件。USB につなぐ表示灯についての ThingM 名義の特許は、この検索では出てこなかった | 見つかった 1 件は対象が別のもので、記録上は失効している |

## 調べていないこと

- **USPTO の商標データベースそのもの**。自動では引けなかった。「blink(1)」が登録されているかどうかは確認できていない
- **日本を含む米国以外**の商標・特許・意匠 (J-PlatPat、EUIPO、WIPO など)
- **ThingM 以外の名義**の特許 (「USB で色を変える表示灯」一般についての第三者の特許)。意匠 (デザイン特許)
- Google Patents の検索は名義人・発明者の文字列の一致によるもので、表記の違いや譲渡された特許は拾えていない可能性がある
- 見つかった特許の失効は Google Patents の表示による。USPTO の記録そのものは見ていない

## これからも守ること

- 製品名・説明・USB の文字列 (Manufacturer / Product) に「blink(1)」「ThingM」を入れない。「blink(1) 互換」とも書かない (互換ではない)
- blink(1) の repo からコード・回路・プロトコルを写さない。参考にするのは各部品のデータシートと USB / HID の規格書
- VID/PID は ThingM のもの (VID 0x27B8) を使わない。pid.codes の試験用 PID を使う (README の「今後」を参照)

## 出典 (2026-12-13 に確認)

- blink(1) の repo の README と LICENSE.txt: <https://github.com/todbot/blink1>
- OSHWA 認証 US000051: <https://certification.oshwa.org/us000051.html>
- ThingM Legal & Credits: <https://thingm.com/legal-credits>
- US8604908B1: <https://patents.google.com/patent/US8604908B1/en>
- Google Patents (名義人 ThingM の検索): <https://patents.google.com/?assignee=ThingM>
