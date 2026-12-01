# Orre iPhone 移植の進捗

## 2026年12月1日（日本時間）

- コミット `985f4aa070a81b709cc9aadf58087cf9bcfb0163`
- 未解決件数 **335件**。原作552単位と固定 Metal を含む全体厳格リンク。その他のリンクエラーは0件。 [Mac Actions](https://github.com/kyomasakilapi-create/orre-ios-native-probe/actions/runs/46603621916)
- 分類別内訳は戦闘拡張108、行列・ベクトル39、通信対戦34、OS・CPU・キャッシュ29、描画・映像・描画計測27、XD固有連携21、音声・ARAM/DSP 20、メモリーカード20、入力・シリアル14、原作C++・ランタイムABI 14、リソース・文字・モデル8、FIFO 1、DVD 0。
- **次にやること**。戦闘拡張108件の固定版提供元を特定し、iPhone arm64 で原作呼び出しのABIと照合して接続する。全体厳格リンクを再生成する。
