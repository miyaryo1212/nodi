# blink(1) の権利の確認 (2026-12-13)

**English summary:** Before publishing, we did a light, web-only check that this project does not
infringe rights in ThingM's blink(1), the best-known USB status light. We found no concern: this
project uses none of blink(1)'s name, logo, code, schematics, enclosure or HID protocol; the only
ThingM patent we found is unrelated and lapsed. This is not legal advice.

公開の前に、同じ種類の製品でいちばん知られている blink(1) (ThingM) の権利を侵害していないかを、
web で調べられる範囲で軽く確かめた。法律の専門家による確認ではない。

## 結論

**懸念は見つからなかった。公開してよいと判断した。**

| 観点 | 調べたこと | この project での扱い |
|---|---|---|
| 商標 | ThingM は repo の README と LICENSE.txt で「'blink(1)' is a trademark of ThingM Corporation」と表示している。ThingM の Legal ページが「登録商標」としているのは「THINGM」とロゴだけ | 名前は説明的な `usb-status-lamp`。「blink(1)」の名前・ロゴは製品名・repo 名・USB の文字列のどこにも使わない。名前が出てくるのは、この文書と、README の「無関係である」という注記だけ |
| ライセンス | blink(1) の repo (`todbot/blink1`) は CC BY-SA (README は 3.0、LICENSE.txt は 4.0 と書いてあり、食い違っている)。OSHWA の認証 US000051 (2016-10-04) | blink(1) のコード・回路図・基板・ケース・HID プロトコルは見ていないし写していない。回路・ファーム・プロトコル・ケースはすべて新しく作った。派生物ではないので CC BY-SA の継承 (ShareAlike) は生じない |
| 特許 | Google Patents で名義人 ThingM を検索して出たのは 1 件: US8604908B1「Article storage system with closely-coupled, article-specific display」(RFID と表示つきの収納棚、2008 年出願)。維持費の未納で 2018-01-08 に失効と表示されている。USB につなぐ表示灯についての特許は見つからなかった | 該当なし。「USB HID で色を変える LED」は一般的な構成で、同じ種類の製品・自作例が多数ある |

## 確かめていないこと

- **商標の登録の有無**: USPTO の商標検索は自動で引けず、「blink(1)」が登録されているかどうかは確認できていない
  (web 検索では ThingM 名義の登録は出てこなかった)。登録の有無にかかわらず、この project は名前を使わないので結論は変わらない
- **日本での商標・特許**: J-PlatPat は調べていない
- **特許の網羅性**: 調べたのは名義人 ThingM と創業者の名前だけ。第三者の特許は調べていない

## これからも守ること

- 製品名・説明・USB の文字列 (Manufacturer / Product) に「blink(1)」「ThingM」を入れない。「blink(1) 互換」とも書かない (互換ではない)
- blink(1) の repo からコード・回路・プロトコルを写さない。参考にするのは各部品のデータシートと USB / HID の規格書
- VID/PID は ThingM のもの (VID 0x27B8) を使わない。pid.codes のテスト用 PID を使う (README の「今後」を参照)

## 出典 (2026-12-13 に確認)

- blink(1) の repo の README と LICENSE.txt: <https://github.com/todbot/blink1>
- OSHWA 認証 US000051: <https://certification.oshwa.org/us000051.html>
- ThingM Legal & Credits: <https://thingm.com/legal-credits>
- US8604908B1: <https://patents.google.com/patent/US8604908B1/en>
- Google Patents (名義人 ThingM の検索): <https://patents.google.com/?assignee=ThingM>
