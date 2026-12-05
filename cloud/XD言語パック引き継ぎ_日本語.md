# XD独自訳の言語パック引き継ぎ

確認対象は build 26 候補のエンジン `7bfce0d`、固定port `8e2c11e1cfd86ba7ccf0b26bc30808ed4449b316` と固定XD `919b71308ac76bf788b5ad8b67c8f7830793eaf1`。D-023の英語版からの独自訳に向けた契約の確認と方式案。エンジン安定化は現行の順序で進める。 [固定版一覧](dependencies.lock.json)

## 現行の接続

| 項目 | 実装済みと残り |
| --- | --- |
| XDと版の識別 | iOSの原作起動は `GXXE01`、disc 0、rev 0、DOL SHA-1 `ff9e752ead9914af0b363ae6c831a34ccce189d2` を照合する。固定PCローダーは `COLO_XD` でXD用にビルドする。`COLO_LANGUAGE` で選ぶのはフォルダーで、パック自体の `game` や版を照合する処理は未実装。 [起動ディスクの照合](../native-ios/core/disc_reader.c#L431) [上流ローダー](https://git.softwareauralabs.com/chase/pokemon-colosseum/src/commit/8e2c11e1cfd86ba7ccf0b26bc30808ed4449b316/host/language.c) |
| 文脈・原文ハッシュ別の置換 | 固定PCの `text.txt` はUTF-8で、`[font 0]`・`[font 1]` の区分と、16進キー、タブ、制御トークン付きの本文を使う。XDの32ビットキーは上位12ビットがグループ、下位20ビットがその中のキー。`GSmsgOpen` のラッパーが翻訳バンクを先頭に置く。同じグループ・フォント・キーの重複は1件に集約し、元のバンクの出所や原文のSHA-256による判定はない。iOSはアーカイブ側とフォント側の補助関数、フォント開閉と字形描画を接続済み。翻訳バンクを追加するラッパー、文脈別の検索、取り込んだパックの起動時の引き渡しは未接続。 [上流ローダー](https://git.softwareauralabs.com/chase/pokemon-colosseum/src/commit/8e2c11e1cfd86ba7ccf0b26bc30808ed4449b316/host/language.c) [iOSの接続対象](../native-ios/tools/xd_player.py#L43) [フォント開閉の接続](../native-ios/tools/symbol_bindings.py#L189) |
| Filesからの文字だけの取り込み | build 26のFilesピッカーは64 KiB以下の `fixture.*` 自作プレビューJSONを検査する。原作用の選択・保存経路は独立しており、XD翻訳パックの取り込みには未対応。D-017のColosseum用保存処理は `Application Support/OrreDiscStore/language-packs/<UUID>/` の `text.txt` と `font.bin` を各16 MiBまで扱い、両方のハッシュを確認して `active-language-pack.json` を原子的に切り替える。 [Filesの入口](../native-ios/app/expanded/main.m#L488) [D-017の保存処理](../native-ios/app/expanded/disc_import.m#L463) |
| GC6J01字形の端末内生成と合成 | `GC6J01` を素材用、`GC6E01` を比較用として実行ディスクと独立に選ぶD-017の仕組みがある。入力ディスクを読み取り専用で開いて照合し、出力の取消・破損時に旧パックを保持する試験は合成コンパイラーで通過済み。実際にGC6J01から字形を抽出し、XDのフォントID・字形寸法に合わせてバンクを組み立て、独自訳と合わせてiOSで表示する処理は未実装。既存の固定PC生成器はColosseumの米・日ペア、XDの米・日ペアを処理する。XD独自訳とGC6J01の字形を組み合わせる生成経路は新規。 [入力と生成の接続点](../native-ios/app/expanded/disc_import.m#L514) [合成保存試験](../native-ios/app/expanded/disc_import_test.m#L218) |

build 26のMac検証記録はディスク取り込み146項目、原作起動ディスク選択21項目、自作プレビューJSONと保存25項目。今回、固定PCローダーをLinuxでコンパイルし、自作の `text.txt` だけを置いたフォルダーで、二つのグループ・フォントの識別、UTF-16BEへの変換と改行制御、同じキーの重複集約を確認した。原作ディスクを使った表示とiPhoneの文字取り込みは未検証。 [build 26のMac検証](https://github.com/kyomasakilapi-create/orre-ios-native-probe/actions/runs/47479430255)

## XD用の方式案

1. PCの既存台帳から冒頭の確認範囲だけを出力する。単一のUTF-8テキストファイルに形式版、`game_id=GXXE01`、disc・rev・DOLの識別値を入れる。各行にはグループ、キー、フォント、選ばれた元バンクを識別する文脈、原文のSHA-256、訳文を持たせる。原文ハッシュの対象はPCとiOSで同じバイト列にし、制御トークンと終端を含める範囲を合成例で固定する。本文以外の画像・字形バイナリなどはパックに含めない。
2. 原作側で選ばれたバンクと原文を基準に文脈・ハッシュを照合し、一致した行だけを使用する。欠落・不一致・曖昧な行は原文へ戻す。同じキーを別の文脈に一括適用しない。文字表示、寸法計測、テキスト参照、制御トークンからの再参照を同じ規則で扱う。
3. 将来の受け渡しは、本人のPCから同一LANで単一ファイルをSafariへ渡し、Filesの「このiPhone内」に保存して、専用の取り込み口で選ぶ案とする。起動ディスクとの照合、重複・制御トークン・長さ・文字集合の検査を終えてから、アプリ内の有効パック参照を原子的に切り替える。XD用の保存先と参照は既存のColosseum用パックから分ける。Git・OneDriveを受け渡しに使わない。
4. 日本語の字形は本人のiPhone内のGC6J01を供給元とし、必要な文字だけをXDのフォントバンクへ追加する。対象フォントと字形寸法・送り幅を照合し、欠字・表示幅は有効化前に確認する。GC6J01を翻訳本文の供給元として設定する必要はない。iPhoneでの取り込みと表示の確認は既存の一括試験に含める。

PCでの小規模検証は、同一キー・別文脈の2件が別々の訳になること、原文ハッシュ違いが原文表示へ戻ること、制御コード・表示幅・欠字・重複・対象版違いを判定できることを合格条件とする。Gitに記録するのは件数・分類・数値・手順・用語の方針。原文、訳文、個別対訳、字形の保管先は本人の端末とし、XD北米版の文章のクラウドAI翻訳には承認済みの範囲を適用する。 [権利・送信ルール](../AGENTS.md#L23)
