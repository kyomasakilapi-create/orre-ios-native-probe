# build 34 取り込み時のブランチ一覧

旧 `origin/main` の `e786ded` から `codex/xd-build34-device` の `96972df` へファストフォワードした。配布済み IPA のソース `6ec14d2` との差分は進捗と実機試験手順の文書。今回の取り込みに伴うコード変更は0件。

取り込み後の `main`（`52eba72`）で、Mac の厳格リンク（原作552単位、未解決0件）、無ディスク90秒、合成の日本語・起動報告の検査が成功した。 [Mac Actions](https://github.com/kyomasakilapi-create/orre-ios-native-probe/actions/runs/48466613642)

build 34 時点のローカルと origin の先端を照合した。「履歴に含む」は Git の祖先関係で確認した。「同等パッチを収録」はコミットのハッシュが異なる同じ変更を `git cherry` で確認した。ブランチはすべて保持した。

| ブランチ | ローカル | origin |
| --- | --- | --- |
| `codex/xd-battle-host` | `4a29d7b` 履歴に含む | `4a29d7b` 履歴に含む |
| `codex/xd-build21-first-frame` | — | `effdcd4` 履歴に含む |
| `codex/xd-build22-device` | `a33bed6` 履歴に含む | `a33bed6` 履歴に含む |
| `codex/xd-build23-device` | `027cee9` 履歴に含む | `027cee9` 履歴に含む |
| `codex/xd-build24-device` | `1c6b409` 履歴に含む | `1c6b409` 履歴に含む |
| `codex/xd-build25-device` | `83d6b54` 履歴に含む | `83d6b54` 履歴に含む |
| `codex/xd-build26-fixes` | `2ba7dec` 履歴に含む | `e59cf25` 履歴に含む |
| `codex/xd-build26-release` | `e786ded` 履歴に含む | — |
| `codex/xd-build27-candidate` | `5fc73ac` 履歴に含む | `5fc73ac` 履歴に含む |
| `codex/xd-build28-audio-render` | `6fec9a7` 履歴に含む | `6fec9a7` 履歴に含む |
| `codex/xd-build34-device` | `96972df` 履歴に含む | `96972df` 履歴に含む |
| `codex/xd-d023-text-import` | `3d4f245` 履歴に含む | `3d4f245` 履歴に含む |
| `codex/xd-device-stabilization` | `34bd3ed` 履歴に含む | `34bd3ed` 履歴に含む |
| `codex/xd-diskless-90s` | `a54f2e7` 同等パッチを収録 | — |
| `codex/xd-fifo-link` | `6c8f991` 履歴に含む | `985f4aa` 履歴に含む |
| `codex/xd-followup-progress` | `c82a08d` 履歴に含む | — |
| `codex/xd-japanese-display` | `c408128` 履歴に含む | `c408128` 履歴に含む |
| `codex/xd-japanese-files-picker` | `00b9780` 履歴に含む | `00b9780` 履歴に含む |
| `codex/xd-japanese-source-registration` | `415ad67` 履歴に含む | `415ad67` 履歴に含む |
| `codex/xd-move-end-audit` | — | `fcb589a` 履歴に含む |
| `codex/xd-native-japanese` | `478b861` 履歴に含む | `478b861` 履歴に含む |
| `codex/xd-one-handed-touch` | `8e8f314` 履歴に含む | `8e8f314` 履歴に含む |
| `codex/xd-online-verification` | `5a22553` 履歴に含む | `5a22553` 履歴に含む |
| `codex/xd-pad-tap-latch` | `9aadd1a` 同等パッチを収録 | — |
| `codex/xd-retail-input` | `fe1bce0` 変更を収録（下記） | — |
| `codex/xd-save-restart` | `0c62c82` 同等パッチを収録 | — |
| `codex/xd-silent-mode` | `327f500` 履歴に含む | `327f500` 履歴に含む |
| `codex/xd-stability-verification` | — | `174d571` 履歴に含む |
| `codex/xd-stream-predictor` | — | `9f04f54` 履歴に含む |
| `codex/xd-title-selection-integration` | `4960993` 履歴に含む | `4960993` 履歴に含む |

ローカルの `codex/xd-retail-input` はタッチ・外部コントローラー入力を導入した旧作業。取り込み済みの `c86fdc7` と `git range-diff` を比較し、現在のヘッダー・画面初期化・Mac 90 秒試験への適用位置の違いを確認した。旧コミットとの比較に使えるため作業ツリーとともに保持した。ソースに追加で取り込む必要がある変更は見つからなかった。
