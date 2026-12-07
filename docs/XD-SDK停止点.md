# XDのSDK停止点

2026年12月7日。build 26の実機報告では、オープニング終了後の最初の戦闘演出で、パーティクルが描画トークンを発行したときにSIGABRTが起きた。共有されたスタックの入口は `GXSetDrawSync`。修正版は同じSDKの入口からトークンを実FIFOに書き込み、Metalの完了後に公開する。通知は既存の割り込みイベントキューの順序に従う。

## 移植層の一括確認

直接の `abort`、実行時 `assert`、`__builtin_trap` を次のファイル集合で走査した。数は行数。共通のガードから間接的に停止する呼び出しと、固定上流の全範囲・生成物の実行到達性は別途照合が必要。

| 領域 | 直接停止候補 | 分類と扱い |
| --- | --- | --- |
| GX | `gx_copy.c` 30、`gx_geometry.c` 13、`xd_fifo_sdk.cpp` 1、`xd_gx_matrices.cpp` 1、`xd_projection_bridge.c` 2 | トークン発行は実FIFOへ接続。コピーの範囲・出力形式、FIFOの寿命・整列・状態、行列の書込範囲、割り込み文脈、通知キュー上限は保持。合成EFBの `GXSetDispCopyYScale` は等倍だけ対応。固定レンダラーの内部停止は頂点レイアウト不整合とメモリー確保失敗を確認。 |
| OS | `runtime_core.c` 6、`os_alarm.c` 11、`os_context.c` 6、`os_threads.c` 12 | スケジューラーが進めない状態、待機中のキューの再初期化、不正な文脈・割り込み・リソースを拒否する。協調スレッド以外の割り込み、`OSCancelThread`、優先度継承、実行経路から呼ばれるかは未確認。 |
| DVD | `dvd_services.c` 7 | `DVDInit` と `DVDSetAutoFatalMessaging` の未接続、完了・取消の照合、コールバックの解決に関する停止。読込失敗は既存の結果経路で通知する。 |
| PAD | `xd_pad.c` 7 | 実行文脈・結果の書込先・コールバック・通知キューを検証する。コントローラー未接続は通常の戻り値。 |
| CARD | `xd_card_bridge.c` 5 | 保存先と引数、不正な処理順、非同期完了の確保・登録で停止する。カードの通常エラーは既存の戻り値を使う。 |
| AI／DSP／ARAM | `xd_ai.c` 9、`xd_dsp.c` 5、`xd_aram.c` 7 | DMAの範囲と整列、初期化状態、コールバック／通知、確保失敗に関する停止。Apple出力の準備失敗はOSStatusと既存の再試行で報告する。 |

走査の再現手順

```sh
git ls-files 'native-ios/core/*' 'native-ios/renderer-check/*' |
  rg '/(gx_|xd_fifo|xd_gx|xd_projection|os_|runtime_core|dvd_|xd_pad|xd_si|xd_card|xd_ai|xd_dsp|xd_aram|.*musyx).*\.(c|cpp|mm)$' |
  xargs rg -n '\babort\s*\(|\bassert\s*\(|\b__builtin_trap\s*\('
```

残件は、各候補の呼び出し元を戦闘・フィールド・セーブの実行経路に対応付け、続行しても状態を壊さないことが確認できた停止を診断と戻り値へ置き換えること。メモリー範囲・描画バッファーの所有権・ゲストコールバックに関する障害では正常完了を返せない。
