"""厳格リンク診断の未解決シンボルを、接続先ごとに数える。"""
import re


CATEGORIES = tuple((name, re.compile(pattern)) for name, pattern in (
    ('FIFO', r'_colo_xd_layer_fifo_size|_(?:orre_xd_|orre_sms_)?(?:GXPC_Fifo|colo_wgpipe|colo_mmio|GX(?:Init|Set|Save|Get)(?:CPU|GP)?Fifo)'),
    ('戦闘拡張', r'_colo_(?:gen4_|exp_panel_|move_category|mechanics_special_defense|infinite_tms|exp_all_|cheat_|battle_|effect_script|quick_moves_vs)'),
    ('通信対戦', r'_colo_online_'),
    ('行列・ベクトル', r'_(?:C_(?:MTX|QUAT|VEC)|PS(?:MTX|VEC|QUAT))'),
    ('音声・ARAM/DSP', r'_(?:AI|AR|DSP|colo_aram_base$|colo_volume_group$)'),
    ('メモリーカード', r'_CARD'),
    ('OS・CPU・キャッシュ', r'_(?:OS|__OS|DB|DC|LC|PPC|PortGSthread_|colo_xd_alloc_failed$|colo_xd_lock_hold$)'),
    ('入力・シリアル', r'_(?:PAD|SI|colo_pick_cursor|colo_pick_stick)'),
    ('描画・映像・描画計測', r'_(?:GX|VI|PERF|THP|colo_vi_|colo_fps$|colo_console_frame$|colo_prompt_sprite$|colo_xd_(?:clock_scale|console_frames|frame_|whole_frame_time)|sms_msl_)'),
    ('DVD', r'_DVD'),
    ('リソース・文字・モデル', r'_(?:colo_bundle_|colo_deck_pokemon_rows$|colo_pack_model$|colo_trainer_model$|_Z1[78]colo_msg_glyph_)'),
    ('原作C++・ランタイムABI', r'_(?:_Z(?:N|da|dl)|__copy$|__nw[ae]?__|hsd|port_ptr32_trap$|stricmp$)'),
    ('XD固有連携', r'_colo_'),
))


def count_link_categories(symbols):
    counts = dict.fromkeys((name for name, _ in CATEGORIES), 0)
    counts['未分類'] = 0
    for symbol in symbols:
        category = next((name for name, pattern in CATEGORIES if pattern.match(symbol)), '未分類')
        counts[category] += 1
    return dict(sorted(counts.items(), key=lambda row: -row[1]))
