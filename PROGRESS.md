# Orre iPhone 移植の進捗

## 2026年12月1日（日本時間）

- コミット `985f4aa070a81b709cc9aadf58087cf9bcfb0163`
- 未解決件数 **335件**。原作552単位と固定 Metal を含む全体厳格リンク。その他のリンクエラーは0件。 [Mac Actions](https://github.com/kyomasakilapi-create/orre-ios-native-probe/actions/runs/46603621916)
- 分類別内訳は戦闘拡張108、行列・ベクトル39、通信対戦34、OS・CPU・キャッシュ29、描画・映像・描画計測27、XD固有連携21、音声・ARAM/DSP 20、メモリーカード20、入力・シリアル14、原作C++・ランタイムABI 14、リソース・文字・モデル8、FIFO 1、DVD 0。
- **次にやること**。戦闘拡張108件の固定版提供元を特定し、iPhone arm64 で原作呼び出しのABIと照合して接続する。全体厳格リンクを再生成する。

## 2026年12月1日（日本時間） — TM・経験値の接続

- コミット `167fd6fdbfbf370bd87c97aff3b6612cacb944ea`
- 未解決件数 **326件**（335件から9件減）。原作552単位と固定 Metal で実測。TM・経験値8件、キャッシュ1件、描画互換2件、ポインターABI 1件が解決し、経験値パネルの開始・登録・表示3件が新たに現れた。その他のリンクエラーは0件。 [Mac Actions](https://github.com/kyomasakilapi-create/orre-ios-native-probe/actions/runs/46608669149)
- 分類別内訳は戦闘拡張103、行列・ベクトル39、通信対戦34、OS・CPU・キャッシュ28、描画・映像・描画計測25、XD固有連携21、音声・ARAM/DSP 20、メモリーカード20、入力・シリアル14、原作C++・ランタイムABI 13、リソース・文字・モデル8、FIFO 1、DVD 0。
- **次にやること**。行列・ベクトル32件の候補 `0b230d153563ac501f27d10e8ca98a4cc078cbb7` を Mac で照合し、残件を再集計する。並行して、戦闘拡張の世代設定・技分類を固定版の実装に接続する。経験値パネルは原作のポケモン・リソース呼出しに加え、入力状態とフォントの提供元を接続する。 [検証中の Mac Actions](https://github.com/kyomasakilapi-create/orre-ios-native-probe/actions/runs/46609975804)

## 2026年12月1日（日本時間） — 行列・ベクトルの接続

- コミット `0b230d153563ac501f27d10e8ca98a4cc078cbb7`
- 未解決件数 **294件**（326件から32件減）。原作552単位と固定 Metal で実測。新規の未解決シンボルとその他のリンクエラーはともに0件。 [Mac Actions](https://github.com/kyomasakilapi-create/orre-ios-native-probe/actions/runs/46609975804)
- 分類別内訳は戦闘拡張103、通信対戦34、OS・CPU・キャッシュ28、描画・映像・描画計測25、XD固有連携21、音声・ARAM/DSP 20、メモリーカード20、入力・シリアル14、原作C++・ランタイムABI 13、リソース・文字・モデル8、行列・ベクトル7、FIFO 1、DVD 0。
- **次にやること**。世代ルールと技分類14件の候補 `bf8a163b0060d22db43463ad18fde74f078faa79` を Mac で照合し、残件を再集計する。残る戦闘拡張は、原作の天候・特性・状態変更のコールバックを型照合して順次接続する。 [検証中の Mac Actions](https://github.com/kyomasakilapi-create/orre-ios-native-probe/actions/runs/46610596381)
