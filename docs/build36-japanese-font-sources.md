# GC6J01の字形とPC向け比較

build 35はf0 160/327字、f1 7/181字。起動報告と画面の差し替え集計は、それぞれ19件と26件だった。

## 読込元

固定の北米版コロシアムでは、`GSmsgFontOpen` が起動時にDOL内のフォント列を3回開く。ゲーム中はフィールド側のFSYS資源番号6を `floorReadFontPostFunc` が受け、同じ関数で開く。共通RELの初期化は `tableResBiosGetResPtr` が参照する資源表を登録する。この北米版の資源番号1はフォント列終端を指す。GC6J01の実機で、その番号と開始アドレスが同一かは未照合。 [起動処理](https://github.com/chasem-dev/pkmn-colosseum/blob/c2684d5dfc059603c7cb4c0063a9c383b5de8111/src/game/main.c) [共通資源表](https://github.com/chasem-dev/pkmn-colosseum/blob/c2684d5dfc059603c7cb4c0063a9c383b5de8111/src/rel/common_rel/table_res_data.c)

端末ではDOL、名前で照合した `common.fsys` の `common_rel` または `common.rel`、資源番号6の順にフォントを探す。メンバー番号0への固定を外し、RELのセクションオフセットとフラグを分けた。起動報告に共有RELのメンバー番号、各フォントで認識した辞書エントリーの合計、訳文に利用できる字形数を記録する。合成ディスクでメンバー1の共有RELから採用できることを確認した。GC6J01実ディスクの原作呼び出し元・全字の網羅は端末側の確認が必要。

## PC向け

- `00003C3E/f1` の実機原文は12バイト、終端位置12、制御0個、SHA-256の報告値は `93c7a157…`。全文字列は本文に未記載。0.1.2と0.1.6の候補SHA-256はいずれも `c4849d83342b04311aaf1ce582599b0b31663c6e5396ff3008644aaa0b4396ce`。パックには原文の長さ・終端位置が入っていない。PCでも同じ項目の原文長・終端位置を取り、次回の起動報告に残る実機の完全なSHA-256と比較する。
- 再計測対象の15件は `0000046D/f1`、`000007F1/f1`、`00000809/f1`、`00001B7C/f1`、`0000429B/f1`、`0000429C/f1`、`000042A0/f1`、`0000445C/f0`、`00004E36/f0`、`00004E38/f0`、`00004E39/f0`、`00009C46/f0`、`00009C47/f0`、`00009C49/f0`、`0000DECE/f0`。起動報告にIDごとの原文・訳文の最大行幅、超過ピクセル数、差し込みなどの制御区間で超えた量を追加した。端末で字形が揃った状態の実測値は未取得。
- 実機試験用の0.1.6は1,488件。SHA-256 `26a4b4a5f52cd4dc40b012430d727007b3636925042d97a42c777f8a172a200b`。 [本人専用の日本語パック0.1.6](https://github.com/kyomasakilapi-create/orre-ios-device-builds/blob/main/language-packs/xd-independent-ja/0.1.6/xd-independent-ja-0.1.6.json)
