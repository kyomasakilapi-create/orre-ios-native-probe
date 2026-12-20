"""Synthetic fixtures for the stock-disc call and dispatch rules."""
import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'tools'))
from colosseum_g1_aliases import normalize_title_menu, trace_title_cursor
from colosseum_g1_hooks import restore_retail_script_dispatch, select_retail_calls


class ColosseumRetailAbiTests(unittest.TestCase):
    def test_stock_hero_keeps_the_requested_resource_id(self):
        source = """declare dso_local i32 @colo_player_hero(i32)
define i32 @choose(i32 %model) {
  %first = call i32 @colo_player_hero(i32 noundef %model)
  %second = call i32 @colo_player_hero(i32 noundef %first)
  ret i32 %second
}
"""
        result = select_retail_calls('game_hero_move', source)
        self.assertIn('%first = or i32 %model, 0', result)
        self.assertIn('%second = or i32 %first, 0', result)
        self.assertNotIn('@colo_player_hero', result)
        with self.assertRaisesRegex(ValueError, '呼出ABI'):
            select_retail_calls('game_hero_move', source.replace('i32 noundef %first', 'i64 noundef %first'))

    def test_title_menu_passes_unsigned_byte_and_records_the_selection_result(self):
        source = """declare dso_local i32 @menuOpenCustom(i32 noundef, ...) #1
define i32 @titleMenuMain(i32 %active, ptr %data) {
  %selection = call i32 (i32, i32, ptr, i32, i32, i32, ...) @menuOpenCustom(i32 noundef 170, i32 noundef %active, ptr noundef %data, i32 noundef 0, i32 noundef 1, i32 noundef 0) #3
  ret i32 %selection
}
"""
        result = normalize_title_menu(source)
        self.assertIn('ptr noundef %data, i32 noundef 0, i8 noundef zeroext 1, i32 noundef 0', result)
        self.assertLess(result.index('call void @orre_gc6e01_title_menu_requested()'),
                        result.index('%selection = call i32'))
        self.assertIn('call void @orre_gc6e01_title_menu_result(i32 %selection)', result)
        with self.assertRaisesRegex(ValueError, 'タイトルメニュー'):
            normalize_title_menu(source.replace('i32 noundef 170', 'i32 noundef 171'))

    def test_title_cursor_trace_observes_the_existing_input_handler(self):
        source = """define dso_local void @menuCursorNormal(ptr noundef %window) #0 {
entry:
  call void @ChangeCursor(ptr %window)
  ret void
}
"""
        result = trace_title_cursor(source)
        events = ['call i32 @orre_gc6e01_title_cursor(ptr %window)',
                  'call void @ChangeCursor(ptr %window)',
                  'call void @orre_gc6e01_title_cursor_changed(ptr %window, i32 %orre.title.cursor)']
        timestamps = [result.index(event) for event in events]
        self.assertEqual(timestamps, sorted(timestamps))
        with self.assertRaisesRegex(ValueError, '終了箇所'):
            trace_title_cursor(source.replace('  ret void', '  ret void\n  ret void'))

    def test_stock_script_keeps_the_original_command_table(self):
        functions = []
        for name in ('wsRunEndOfTurnScript', 'wsRunEndOfTurnScript2'):
            functions.append(f"""define i32 @{name}(i32 %op) {{
entry:
  %test = icmp eq i32 %op, 255
  br i1 %test, label %extended, label %normal

extended: ; preds = %entry
  %retiredResult = call i32 () @colo_ws_extended() #3
  br label %done

normal:
  call void @command_table(i32 %op)
  br label %done

done:
  ret i32 1
}}
""")
        source = 'declare i32 @colo_ws_extended()\n' + ''.join(functions)
        result = restore_retail_script_dispatch('game_fight_range_exact_8022FE20', source)
        self.assertEqual(result.count('br label %normal'), 2)
        self.assertEqual(result.count('call void @command_table(i32 %op)'), 2)
        self.assertNotIn('@colo_ws_extended', result)
        with self.assertRaisesRegex(ValueError, '戻り値'):
            restore_retail_script_dispatch('game_fight_range_exact_8022FE20',
                                           source.replace('ret i32 1', 'ret i32 %retiredResult'))
        with self.assertRaisesRegex(ValueError, '分岐が一致しません'):
            restore_retail_script_dispatch('game_fight_range_exact_8022FE20', source.replace('%op, 255', '%op, 254'))


if __name__ == '__main__':
    unittest.main()
