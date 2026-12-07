# XDのSDK停止点

2026年12月7日。build 26の実機報告では、オープニング終了後の最初の戦闘演出で、パーティクルが描画トークンを発行したときにSIGABRTが起きた。共有されたスタックの入口は `GXSetDrawSync`。修正版は同じSDKの入口からトークンを実FIFOに書き込み、Metalの完了後に公開する。通知は、FIFO再生で完了したトークンをひとつのイベントにまとめ、記録順に届ける。これによりパーティクルが一回の再生で多数のトークンを発行しても、各トークンでOSイベント枠を消費しない。

## 移植層の一括確認

直接の `abort`、実行時 `assert`、`__builtin_trap` を次のファイル集合で走査した。数は行数。共通のガードから間接的に停止する呼び出しと、固定上流の全範囲・生成物の実行到達性は別途照合が必要。

| 領域 | 直接停止候補 | 分類と扱い |
| --- | --- | --- |
| GX | `gx_copy.c` 32、`gx_geometry.c` 13、`xd_fifo_sdk.cpp` 1、`xd_gx_matrices.cpp` 1、`xd_projection_bridge.c` 2 | トークン発行は実FIFOへ接続。コピーの範囲・出力形式、FIFOの寿命・整列・状態、行列の書込範囲、割り込み文脈、通知キュー上限は保持。合成EFBの `GXSetDispCopyYScale` は等倍だけ対応。固定レンダラーの内部停止は頂点レイアウト不整合とメモリー確保失敗を確認。 |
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

## 直接停止を含む関数

構文木で停止呼び出しを含む関数を列挙した。固定portのGXレンダラーでは `fatal` 呼び出しも含めた。行番号は候補のコードと固定port上の停止位置。依存先の停止が呼び出し元に伝播する範囲は、実行経路の照合対象に残す。

| ソース | 直接停止する関数と停止行 |
| --- | --- |
| `ext/sms_gx/src/gx_fifo.cpp` | `fatal` (62)、`buildSetup` (889)、`pipeGrow` (1471) |
| `ext/sms_gx/src/gx_glthread.cpp` | `reserve` (158) |
| `ext/sms_gx/src/gx_render.cpp` | `reserve` (368) |
| `ext/sms_gx/src/mtl/glmtl_device.mm` | `Ring::alloc` (183) |
| `ext/sms_gx/src/vk/glvk_device.cpp` | `submitSegment` (241)、`Ring::alloc` (572) |
| `native-ios/core/dvd_services.c` | `DVDInit` (239)、`done` (296, 299, 304)、`orre_dvd_shutdown` (313, 315)、`DVDSetAutoFatalMessaging` (351) |
| `native-ios/core/gx_copy.c` | `required` (26)、`checked` (29)、`colo_GXSetCopyClear` (94)、`GXSetDispCopySrc` (97)、`GXSetDispCopyDst` (100)、`GXSetDispCopyYScale` (101)、`GXSetDispCopyGamma` (102)、`GXSetDispCopyFrame2Field` (103)、`GXSetCopyClamp` (104)、`GXSetCopyFilter` (106, 107, 111, 112)、`GXCopyDisp` (117)、`index_at` (118)、`GXPokeZ` (121)、`notify` (129, 130, 132)、`completed` (143)、`set_callback` (155)、`marker` (160)、`GXSetDrawDone` (161)、`orre_gx_copy_set_sync_backend` (163)、`orre_gx_copy_gpu_sync` (171, 174, 179)、`GXDrawDone` (194, 196)、`GXFlush` (198)、`GXPixModeSync` (199)、`orre_gx_copy_shutdown` (202) |
| `native-ios/core/gx_geometry.c` | `required` (19)、`GXClearVtxDesc` (42)、`GXSetVtxDesc` (44)、`GXSetVtxAttrFmt` (49)、`GXSetArray` (55)、`GXBegin` (157, 159)、`GXEnd` (161)、`colo_wgpipe_i8` (162)、`colo_wgpipe_i16` (163)、`colo_wgpipe_i32` (164)、`colo_wgpipe_i64` (165)、`GXCallDisplayList` (168) |
| `native-ios/core/os_alarm.c` | `required` (26)、`memory` (30)、`checked` (35)、`callback` (40)、`find` (51)、`dispatch` (116, 119)、`OSCreateAlarm` (147)、`set` (152)、`OSSetAlarm` (157)、`OSSetPeriodicAlarm` (163) |
| `native-ios/core/os_context.c` | `required` (4)、`orre_context_switch` (7, 9)、`OSGetCurrentContext` (22)、`OSSetCurrentContext` (26)、`OSClearContext` (32) |
| `native-ios/core/os_threads.c` | `memory` (40)、`logical` (43)、`required` (46)、`select_thread` (119)、`safe` (131)、`finish_thread` (143)、`reap` (164)、`OSSuspendThread` (268)、`OSInitThreadQueue` (282)、`OSSleepThread` (287)、`OSJoinThread` (310)、`OSDetachThread` (321) |
| `native-ios/core/runtime_core.c` | `required` (52)、`orre_runtime_ticks` (120)、`OSSetArenaLo` (220)、`OSSetArenaHi` (225)、`OSSetSoundMode` (250)、`OSSetProgressiveMode` (252) |
| `native-ios/core/xd_ai.c` | `orre_xd_musyx_output` (41, 45)、`dma_completed` (143)、`interface` (203, 208)、`AIInit` (215)、`AIInitDMA` (221, 223)、`AIRegisterDMACallback` (231) |
| `native-ios/core/xd_aram.c` | `active_runtime` (11)、`aram` (20)、`ARStartDMA` (49)、`ARQSetChunkSize` (73)、`ARQPostRequest` (87, 91, 105) |
| `native-ios/core/xd_card_bridge.c` | `card_address_or_zero` (15)、`orre_rules_card_defer` (82, 84)、`orre_rules_card_call` (88)、`orre_rules_card_invalidate` (96) |
| `native-ios/core/xd_dsp.c` | `dsp` (10)、`report_task` (22)、`notify` (28)、`DSPAddTask` (35)、`DSPSendMailToDSP` (69) |
| `native-ios/core/xd_pad.c` | `pad` (148, 151)、`PADSetSamplingCallback` (169, 170)、`PADRead` (207)、`PADControlAllMotors` (245)、`SIGetTypeAsync` (274) |
| `native-ios/core/xd_projection_bridge.c` | `colo_xd_camera_in_part` (16, 20) |
| `native-ios/renderer-check/xd_fifo_sdk.cpp` | `rejected` (71) |
| `native-ios/renderer-check/xd_gx_matrices.cpp` | `matrixBytes` (18) |

## 固定XDで検出した直接呼び出し

build 26の固定変換IRから、SDKの公開入口への直接呼び出しを抽出した。同名単位はバインディング済みのIRを優先した。関数値を経由する呼び出し、Cのアプリ側起動コード、実機での到達はこの件数に含まない。

| SDK | 直接呼び出しの数 | 変換単位 |
| --- | ---: | --- |
| `GXSetDrawSync` | 1 | `game_pxdvs_GSAPI_GSgfxM_token` |
| `GXReadDrawSync` | 1 | `game_pxdvs_GSAPI_GSgfxM_token` |
| `GXSetDrawSyncCallback` | 2 | `game_pxdvs_GSAPI_GSgfxM_gpu` |
| `GXSetDrawDone` | 1 | `game_pxdvs_GSAPI_GSgfxM_render` |
| `GXDrawDone` | 3 | `game_pxdvs_GSAPI_GSgfxM_gpu`、`game_pxdvs_GSAPI_GSgfxM_video` |
| `GXSetDispCopyYScale` | 0 | 検出なし |
| `OSCancelThread` | 0 | 検出なし |
| `OSSetThreadPriority` | 0 | 検出なし |
| `OSSuspendThread` | 1 | `game_agbCommunication` |
| `OSInitThreadQueue` | 2 | `gba_GBA`、`musyx_runtime_hw_dolphin` |
| `OSSetSoundMode` | 2 | `game_pxdvs_GSAPI_GSsnd_GSsnd` |
| `OSSetProgressiveMode` | 2 | `game_menuLogoDemo` |
| `DVDInit` | 1 | `game_pxdvs_GSAPI_GSdvd_GSdvd` |
| `DVDSetAutoFatalMessaging` | 1 | `game_pxdvs_GSAPI_GSdvd_GSdvd` |
| `PADSetSamplingCallback` | 1 | `game_pxdvs_GSAPI_GSinput_GSinput` |
| `PADRead` | 1 | `game_pxdvs_GSAPI_GSinput_GSinput` |
| `PADControlAllMotors` | 2 | `game_pxdvs_GSAPI_GSinput_GSinput` |
| `SIGetTypeAsync` | 1 | `gba_GBAXfer` |
| `AIInit` | 1 | `game_main` |
| `AIInitDMA` | 2 | `musyx_runtime_hw_dolphin` |
| `AIRegisterDMACallback` | 2 | `musyx_runtime_hw_dolphin` |
| `DSPAddTask` | 1 | `musyx_runtime_hw_dolphin` |
| `DSPSendMailToDSP` | 2 | `musyx_runtime_hw_dolphin` |
| `ARStartDMA` | 0 | 検出なし |
| `ARQSetChunkSize` | 1 | `game_main` |
| `ARQPostRequest` | 3 | `game_pxdvs_GSAPI_GSfsys_fsysCache`、`musyx_runtime_hw_aramdma` |
