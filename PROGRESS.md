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

## 2026年12月1日（日本時間） — 世代ルールと技分類の接続

- コミット `bf8a163b0060d22db43463ad18fde74f078faa79`
- 未解決件数 **280件**（294件から14件減）。原作552単位と固定 Metal で実測。固定版の戦闘ルール14件を接続し、原作のコールバック4件の型も照合した。新規の未解決シンボルとその他のリンクエラーは0件。 [Mac Actions](https://github.com/kyomasakilapi-create/orre-ios-native-probe/actions/runs/46610596381)
- 分類別内訳は戦闘拡張89、通信対戦34、OS・CPU・キャッシュ28、描画・映像・描画計測25、XD固有連携21、音声・ARAM/DSP 20、メモリーカード20、入力・シリアル14、原作C++・ランタイムABI 13、リソース・文字・モデル8、行列・ベクトル7、FIFO 1、DVD 0。
- **次にやること**。特性・天候・状態の7件を、原作コールバックの型を確認して接続する。

## 2026年12月1日（日本時間） — 特性・天候・状態の接続

- コミット `6d7def715a47abea85cea69c46e0e94f6d7499fb`
- 未解決件数 **273件**（280件から7件減）。原作552単位と固定 Metal で実測。特性、技のタイプ、天候、自己暗示、重さによる技威力の処理を接続した。新規の未解決シンボルとその他のリンクエラーは0件。 [Mac Actions](https://github.com/kyomasakilapi-create/orre-ios-native-probe/actions/runs/46611056326)
- 分類別内訳は戦闘拡張82、通信対戦34、OS・CPU・キャッシュ28、描画・映像・描画計測25、XD固有連携21、音声・ARAM/DSP 20、メモリーカード20、入力・シリアル14、原作C++・ランタイムABI 13、リソース・文字・モデル8、行列・ベクトル7、FIFO 1、DVD 0。
- **次にやること**。四元数・レイヤーFIFO容量、キャッシュ・文字列互換、逆行列・回転軸の3候補の Mac 診断を結果ごとに記録する。戦闘の残件は原作ポインターとゲストアドレスが交差するコールバックの用途・型を照合して接続する。 [四元数とFIFO](https://github.com/kyomasakilapi-create/orre-ios-native-probe/actions/runs/46611521732) [キャッシュと文字列](https://github.com/kyomasakilapi-create/orre-ios-native-probe/actions/runs/46611790129) [逆行列と回転軸](https://github.com/kyomasakilapi-create/orre-ios-native-probe/actions/runs/46612201045)

## 2026年12月1日（日本時間） — 四元数とレイヤーFIFO容量の接続

- コミット `5ad35789bb5fa18802ebf4bd0fd2b8bc11918d47`
- 未解決件数 **269件**（273件から4件減）。原作552単位と固定 Metal で実測。四元数3件とFIFO容量1件を接続し、診断JSONに分類別件数を追加した。その他のリンクエラーは0件。 [Mac Actions](https://github.com/kyomasakilapi-create/orre-ios-native-probe/actions/runs/46611521732)
- 分類別内訳は戦闘拡張82、通信対戦34、OS・CPU・キャッシュ28、描画・映像・描画計測25、XD固有連携21、音声・ARAM/DSP 20、メモリーカード20、入力・シリアル14、原作C++・ランタイムABI 13、リソース・文字・モデル8、行列・ベクトル4、FIFO 0、DVD 0、未分類0。
- **次にやること**。データキャッシュ処理と大文字・小文字を区別しない文字列比較を接続する。

## 2026年12月1日（日本時間） — キャッシュと文字列互換

- コミット `164035dd918e13ecf6aeb32480f50550e86e956d`
- 未解決件数 **264件**（269件から5件減）。原作552単位と固定 Metal で実測。キャッシュ4件と文字列比較1件を接続した。その他のリンクエラーは0件。 [Mac Actions](https://github.com/kyomasakilapi-create/orre-ios-native-probe/actions/runs/46611790129)
- 分類別内訳は戦闘拡張82、通信対戦34、描画・映像・描画計測25、OS・CPU・キャッシュ24、XD固有連携21、音声・ARAM/DSP 20、メモリーカード20、入力・シリアル14、原作C++・ランタイムABI 12、リソース・文字・モデル8、行列・ベクトル4、FIFO 0、DVD 0、未分類0。
- **次にやること**。逆行列の戻り値を破棄する呼出しと、回転軸を32ビットで渡す呼出しを型付きにする。

## 2026年12月1日（日本時間） — 逆行列と回転軸のABI

- コミット `a2e81d97a6ba2e1f88be7c94f942287f6e431c57`
- 未解決件数 **261件**（264件から3件減）。原作552単位と固定 Metal で実測。逆行列2件と回転軸1件を接続した。新規の未解決シンボルとその他のリンクエラーは0件。 [Mac Actions](https://github.com/kyomasakilapi-create/orre-ios-native-probe/actions/runs/46612201045)
- 分類別内訳は戦闘拡張82、通信対戦34、描画・映像・描画計測25、OS・CPU・キャッシュ24、XD固有連携21、音声・ARAM/DSP 20、メモリーカード20、入力・シリアル14、原作C++・ランタイムABI 12、リソース・文字・モデル8、行列・ベクトル1、FIFO 0、DVD 0、未分類0。
- **次にやること**。透視投影と任意リソースのバンドル検索、凍結・特性・ダメージ処理を順次 Mac で照合する。新しい未解決参照があれば、実処理の提供元を確認する。 [カメラとバンドル](https://github.com/kyomasakilapi-create/orre-ios-native-probe/actions/runs/46612768570) [戦闘の追加処理](https://github.com/kyomasakilapi-create/orre-ios-native-probe/actions/runs/46613114784)

## 2026年12月1日（日本時間） — カメラ投影とバンドル検索

- コミット `b6e01e9dfa4ba94a42e52d0b39fe367499502e2f`
- 未解決件数 **257件**（261件から4件減）。原作552単位と固定 Metal で実測。原作カメラ3入口で投影範囲を保持するようにして透視投影1件を接続し、固定版のバンドル検索・一覧・読み取り3件を接続した。その他のリンクエラーは0件。 [Mac Actions](https://github.com/kyomasakilapi-create/orre-ios-native-probe/actions/runs/46612768570)
- 分類別内訳は戦闘拡張82、通信対戦34、描画・映像・描画計測25、OS・CPU・キャッシュ24、XD固有連携21、音声・ARAM/DSP 20、メモリーカード20、入力・シリアル14、原作C++・ランタイムABI 12、リソース・文字・モデル5、行列・ベクトル0、FIFO 0、DVD 0、未分類0。
- **次にやること**。凍結・特性・ダメージとアイテム処理5件を照合する。

## 2026年12月1日（日本時間） — 凍結・特性・ダメージの接続

- コミット `9c94ece34ddb84de7d17435078d9b9ee8d05bcb7`
- 未解決件数 **252件**（257件から5件減）。原作552単位と固定 Metal で実測。凍結解除、特性、ダメージ記録、きのみ、アイテム移動拒否の5件を接続した。その他のリンクエラーは0件。 [Mac Actions](https://github.com/kyomasakilapi-create/orre-ios-native-probe/actions/runs/46613114784)
- 分類別内訳は戦闘拡張77、通信対戦34、描画・映像・描画計測25、OS・CPU・キャッシュ24、XD固有連携21、音声・ARAM/DSP 20、メモリーカード20、入力・シリアル14、原作C++・ランタイムABI 12、リソース・文字・モデル5、行列・ベクトル0、FIFO 0、DVD 0、未分類0。
- **次にやること**。PPC同期とOSログの候補 `6776a744fa4a409dda636c3cc0cf57ff1e8cb223` の Mac 診断を確認する。戦闘拡張では `read_battler` が使う原作のポケモン参照・装備・ステータスのABIを照合し、戦闘の選択とダメージ計算に必要な実処理を接続する。 [同期とログ](https://github.com/kyomasakilapi-create/orre-ios-native-probe/actions/runs/46613577484)

## 2026年12月1日（日本時間） — 同期命令とOSログ

- コミット `6776a744fa4a409dda636c3cc0cf57ff1e8cb223`
- 未解決件数 **250件**（252件から2件減）。原作552単位と固定 Metal で実測。PPCの同期要求をホストのメモリーバリアへ接続し、可変引数のOSログをApple arm64の呼出型で照合した。ログは既存の `colo_log` を通じて標準エラー出力へ送る。その他のリンクエラーは0件。 [Mac Actions](https://github.com/kyomasakilapi-create/orre-ios-native-probe/actions/runs/46613577484)
- 分類別内訳は戦闘拡張77、通信対戦34、描画・映像・描画計測25、OS・CPU・キャッシュ22、XD固有連携21、音声・ARAM/DSP 20、メモリーカード20、入力・シリアル14、原作C++・ランタイムABI 12、リソース・文字・モデル5、FIFO 0、行列・ベクトル0、DVD 0、未分類0。
- **次にやること**。戦闘メンバー参照と装備・命中処理11件、命中率・タイプ判定2件、暦と再スケジュール各1件の Mac 診断を順に記録する。その後、戦闘スクリプトの書込みに使う低位ゲスト領域、戦闘乱数、原作の技・戦闘状態参照を接続する。 [装備と命中](https://github.com/kyomasakilapi-create/orre-ios-native-probe/actions/runs/46614108197) [命中率とタイプ](https://github.com/kyomasakilapi-create/orre-ios-native-probe/actions/runs/46614379836) [暦](https://github.com/kyomasakilapi-create/orre-ios-native-probe/actions/runs/46614731736) [再スケジュール](https://github.com/kyomasakilapi-create/orre-ios-native-probe/actions/runs/46615003834)
