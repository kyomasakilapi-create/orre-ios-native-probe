"""原作の未照合GX呼び出しが全体リンクで解決される経路を検査する。"""
import hashlib
from pathlib import Path
import sys
import tempfile
import unittest
from unittest.mock import patch

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'tools'))
from colosseum_gx_archive import (ALLOWED, ARCHIVE_ABI, DEPTH_MAP, DEPTH_TARGETS, DEPTH_UNIT, DRAW_BRIDGE_ABI,
                                  DRAW_REQUIRED_EXPORTS, DRAW_UNIT, GP_METRIC, GP_METRIC_TARGET, GP_METRIC_UNIT,
                                  PIXEL_SYNC_TARGET, THP_BEGIN_TARGET, THP_BEGIN_UNIT, VERTEX_TARGETS,
                                  SYNC_CALLBACK, SYNC_SET,
                                  check_copy_bridge, check_provider_signatures, gate_unit, gx_symbols,
                                  verify_archive_imports)
from colosseum_gx_textures import (GS_TEXTURE_CALL_ABI, GS_TEXTURE_TARGETS, GS_TEXTURE_UNITS, THP_INIT, THP_TEXTURE_UNIT,
                                   gs_texture_width_adapters)
from symbol_bindings import binding_ir


class ColosseumGxArchiveTests(unittest.TestCase):
    def test_thp_begin_expands_only_the_fixed_unsigned_argument_widths(self):
        source = 'declare void @GXBegin(i8 zeroext, i8 zeroext, i16 zeroext)\n'
        exports = {VERTEX_TARGETS['GXBegin']}
        updated, checked, blocked = gate_unit(THP_BEGIN_UNIT, source, exports)
        self.assertIn('@' + THP_BEGIN_TARGET, updated)
        self.assertEqual(checked, {THP_BEGIN_TARGET})
        self.assertFalse(blocked)
        with self.assertRaisesRegex(ValueError, '呼び出しのABI'):
            gate_unit('other', source, exports)
        native = source.replace('i8 zeroext, i8 zeroext', 'i32, i32')
        self.assertIn('@' + VERTEX_TARGETS['GXBegin'], gate_unit('other', native, exports)[0])

    def test_gp_clock_selector_is_bound_only_for_the_fixed_original_call(self):
        original = '''declare void @fn_800BD91C(i32, i32)
define void @fn_80101FB8() {
  call void @fn_800BD91C(i32 noundef 34, i32 noundef 22)
  ret void
}
'''
        exports = {GP_METRIC_TARGET}
        result, checked, blocked = gate_unit(GP_METRIC_UNIT, original, exports)
        self.assertEqual(result, original.replace(GP_METRIC, GP_METRIC_TARGET))
        self.assertEqual(checked, {GP_METRIC_TARGET})
        self.assertFalse(blocked)
        self.assertEqual(gate_unit(GP_METRIC_UNIT, original, set()), (original, set(), set()))
        with self.assertRaisesRegex(ValueError, '参照元が一致しません'):
            gate_unit('unrelated', original, exports)
        with self.assertRaisesRegex(ValueError, '参照元が一致しません'):
            gate_unit(GP_METRIC_UNIT, result, exports)
        with self.assertRaisesRegex(ValueError, '選択値が一致しません'):
            gate_unit(GP_METRIC_UNIT, original.replace('noundef 34', 'noundef 35'), exports)
        with self.assertRaisesRegex(ValueError, '呼出件数が一致しません'):
            gate_unit(GP_METRIC_UNIT, original.replace('  ret void', original.splitlines()[2] + '\n  ret void'), exports)

    @patch('colosseum_gx_archive.gx_symbols')
    def test_gp_clock_selector_requires_the_checked_import_at_link(self, read_symbols):
        with tempfile.TemporaryDirectory() as directory:
            archive = Path(directory) / 'renderer.a'
            archive.write_bytes(b'fixture')
            report = {'archive_sha256': hashlib.sha256(b'fixture').hexdigest(), 'checked_gx_imports': []}
            exports = {GP_METRIC_TARGET}
            objects = [Path('original.o')]
            read_symbols.side_effect = (exports, exports, exports, {GP_METRIC}, exports, exports)
            with self.assertRaisesRegex(ValueError, GP_METRIC_TARGET):
                verify_archive_imports(objects, archive, report)
            report['checked_gx_imports'].append(GP_METRIC_TARGET)
            with self.assertRaisesRegex(ValueError, GP_METRIC):
                verify_archive_imports(objects, archive, report)
            verify_archive_imports(objects, archive, report)

    @patch('colosseum_gx_archive.gx_symbols')
    def test_indirect_texture_archive_requires_the_typed_bridge(self, read_symbols):
        source = 'declare void @fn_800BBC7C(i32, i8 zeroext, i8 zeroext, i8 zeroext, i8 zeroext)\n'
        native = 'GXSetTevIndWarp'
        bridge = 'orre_gc6e01_GXSetTevIndWarp'
        updated, checked, blocked = gate_unit('game_gs_gfx_layer_candidate_800D923C', source, {native})
        self.assertEqual(updated, source.replace('fn_800BBC7C', bridge))
        self.assertEqual(checked, {bridge})
        self.assertFalse(blocked)
        with tempfile.TemporaryDirectory() as directory:
            archive = Path(directory) / 'renderer.a'
            archive.write_bytes(b'fixture')
            report = {'archive_sha256': hashlib.sha256(b'fixture').hexdigest(), 'checked_gx_imports': sorted(checked)}
            read_symbols.side_effect = ({native}, {bridge}, {native}, {native})
            verify_archive_imports([Path('original.o')], archive, report)
            with self.assertRaisesRegex(ValueError, native):
                verify_archive_imports([Path('original.o')], archive, report)

    def test_gs_texture_initializers_adapt_scalar_widths_for_guest_descriptors(self):
        original = '''declare void @GXInitTlutObj(ptr, ptr, i32, i32)
declare void @GXInitTexObj(ptr, ptr, i16 zeroext, i16 zeroext, i32, i32, i32, i32)
define internal void @textureInitGXObjects(ptr %gxTexObj, ptr %gxTlutObj, ptr %image, ptr %palette) {
  %arraydecay = getelementptr inbounds [12 x i8], ptr %gxTlutObj, i32 0, i32 0
  call void @GXInitTlutObj(ptr noundef %arraydecay, ptr %palette, i32 2, i32 256)
  %arraydecay9 = getelementptr inbounds [32 x i8], ptr %gxTexObj, i32 0, i32 0
  call void @GXInitTexObj(ptr noundef %arraydecay9, ptr %image, i16 zeroext 8, i16 zeroext 8, i32 1, i32 0, i32 0, i32 1)
  ret void
}
'''
        units = [name for name in GS_TEXTURE_UNITS if name.startswith('game_gs_texture_')]
        exports = ARCHIVE_ABI.keys() | {'GXInitTlutObj'}
        for unit in units:
            result, checked, blocked = gate_unit(unit, original, exports)
            names = ('GXInitTexObj', 'GXInitTlutObj')
            self.assertEqual(checked, {GS_TEXTURE_TARGETS[name] for name in names})
            self.assertFalse(blocked)
            for name in names:
                self.assertEqual(result.count('@' + GS_TEXTURE_TARGETS[name] + '('), 2)
                self.assertNotIn('@' + name + '(', result)
        self.assertEqual(gate_unit('unrelated', original, exports)[2], set(names))
        for replaced in (
            original.replace('i32 0, i32 0, i32 1)', 'i32 0, i32 0, i8 zeroext 1)'),
            original.replace('ptr noundef %arraydecay9,', 'ptr noundef %arraydecay,'),
            original.replace('inbounds [12 x i8]', 'inbounds [32 x i8]'),
        ):
            with self.assertRaises(ValueError):
                gate_unit(units[0], replaced, exports)
        adapters = gs_texture_width_adapters()
        self.assertIn('trunc i32 %a7 to i8', adapters)
        self.assertIn('trunc i32 %a3 to i16', adapters)
        self.assertIn('call void @orre_xd_GXInitTexObj(', adapters)
        self.assertIn('call void @orre_xd_GXInitTlutObj(', adapters)

    def test_gs_texture_updates_and_loads_reuse_the_guest_descriptors(self):
        original = '''define void @gfxLoadTexture(ptr %0) {
  %add.ptr = getelementptr i8, ptr %0, i32 84
  call void @GXInitTexObjWrapMode(ptr noundef %add.ptr, i32 0, i32 0)
  %add.ptr35 = getelementptr i8, ptr %0, i32 84
  call void @GXInitTexObjLOD(ptr noundef %add.ptr35, i32 0, i32 0, float 0.0, float 0.0, float 0.0, i8 zeroext 0, i8 zeroext 0, i32 0)
  %add.ptr51 = getelementptr i8, ptr %0, i32 116
  call void @GXLoadTlut(ptr noundef %add.ptr51, i32 0)
  %add.ptr54 = getelementptr i8, ptr %0, i32 84
  call void @GXLoadTexObj(ptr noundef %add.ptr54, i32 0)
  ret void
}
'''
        unit = 'game_gs_gfx_layer_candidate_800D85D4'
        result, checked, blocked = gate_unit(unit, original, ARCHIVE_ABI.keys())
        self.assertEqual(checked, {name for name in GS_TEXTURE_CALL_ABI if name.startswith('orre_xd_')})
        self.assertFalse(blocked)
        self.assertTrue(all('@' + name + '(' in result for name in checked))
        with self.assertRaisesRegex(ValueError, 'フィールドまたは呼出順'):
            gate_unit(unit, original.replace('i32 116', 'i32 84'), ARCHIVE_ABI.keys())

    def test_draw_done_uses_the_checked_fifo_completion_bridge(self):
        original = '''declare void @GXSetDrawDoneCallback(ptr)
declare void @GXSetDrawDone()
declare void @GXWaitDrawDone()
declare void @GXDrawDone()
define void @original(ptr %callback) {
  call void @GXSetDrawDoneCallback(ptr %callback)
  call void @GXSetDrawDone()
  call void @GXWaitDrawDone()
  call void @GXDrawDone()
  ret void
}
'''
        result, checked, blocked = gate_unit(DRAW_UNIT, original, DRAW_REQUIRED_EXPORTS)
        self.assertEqual(checked, DRAW_BRIDGE_ABI.keys() - {f'orre_gc6e01_{SYNC_CALLBACK}', f'orre_gc6e01_{SYNC_SET}'})
        self.assertFalse(blocked)
        self.assertEqual(result.count('@orre_gc6e01_GX'), 8)
        incomplete = DRAW_REQUIRED_EXPORTS - {'orre_sms_GXCreateDrawFenceGC6E01'}
        self.assertEqual(gate_unit(DRAW_UNIT, original, incomplete), (original, set(), set()))
        with self.assertRaisesRegex(ValueError, '登録位置が一致しません'):
            gate_unit('other', original, DRAW_REQUIRED_EXPORTS)
        with self.assertRaisesRegex(ValueError, 'ABIが一致しません'):
            gate_unit(DRAW_UNIT, original.replace('void @GXSetDrawDoneCallback', 'ptr @GXSetDrawDoneCallback'),
                      DRAW_REQUIRED_EXPORTS)

    def test_draw_sync_rewrites_only_fixed_units_and_word_abi(self):
        for name, unit, declaration, argument, return_type in (
            (SYNC_CALLBACK, 'game_gapp_exact_80101FB8', 'ptr', 'ptr %callback', 'ptr'),
            (SYNC_SET, 'game_gapp_exact_80101B90', 'i32', 'i32 3', 'void'),
        ):
            with self.subTest(name=name):
                ir = f'declare {return_type} @{name}({declaration})\n  call {return_type} @{name}({argument})\n'
                rewritten, checked, blocked = gate_unit(unit, ir, DRAW_REQUIRED_EXPORTS)
                self.assertFalse(blocked)
                self.assertEqual(checked, {f'orre_gc6e01_{name}'})
                self.assertNotIn(f'@{name}(', rewritten)
                with self.assertRaisesRegex(ValueError, '登録位置が一致しません'):
                    gate_unit(DRAW_UNIT, ir, DRAW_REQUIRED_EXPORTS)

    def test_thp_texture_records_keep_the_three_guest_planes_separate(self):
        original = 'define void @THPGXYuv2RgbDraw(ptr %data) {\n'
        for plane in range(3):
            obj = f'%tobj{plane}'
            original += f'''  {obj} = alloca %struct.GXTexObj, align 4
  call void @GXInitTexObj(ptr noundef {obj}, ptr %data, i16 zeroext 8, i16 zeroext 8, i32 1, i32 0, i32 0, i8 zeroext 0)
  call void @GXInitTexObjLOD(ptr noundef {obj}, i32 0, i32 0, float 0.0, float 0.0, float 0.0, i8 zeroext 0, i8 zeroext 0, i32 0)
  call void @GXLoadTexObj(ptr noundef {obj}, i32 {plane})
'''
        original += '  ret void\n}\n'
        raw = {'GXInitTexObj', 'GXInitTexObjLOD', 'GXLoadTexObj'}
        exports = ARCHIVE_ABI.keys() | raw
        result, checked, blocked = gate_unit(THP_TEXTURE_UNIT, original, exports)
        self.assertEqual(checked, {THP_INIT, 'orre_xd_GXInitTexObjLOD', 'orre_xd_GXLoadTexObj'})
        self.assertFalse(blocked)
        self.assertTrue(all(result.count('@' + name + '(') == 3 for name in checked))
        self.assertEqual(gate_unit('unrelated', original, exports)[2], raw)
        with self.assertRaisesRegex(ValueError, 'フィールドまたは呼出順'):
            gate_unit(THP_TEXTURE_UNIT, original.replace('@GXLoadTexObj(ptr noundef %tobj2',
                                                         '@GXLoadTexObj(ptr noundef %tobj1'), exports)

    def test_port_pbrfx_uses_only_its_native_stack_descriptor(self):
        source = '''define internal void @set_state(ptr %image) {
  %obj = alloca %struct.TexObj, align 4
  call void @GXInitTexObj(ptr noundef %obj, ptr %image, i16 zeroext 8, i16 zeroext 8, i32 1, i32 0, i32 0, i8 zeroext 0)
  call void @GXInitTexObjLOD(ptr noundef %obj, i32 0, i32 0, float 0.0, float 0.0, float 0.0, i8 zeroext 0, i8 zeroext 0, i32 0)
  call void @GXLoadTexObj(ptr noundef %obj, i32 0)
  ret void
}
'''
        names = {'GXInitTexObj', 'GXInitTexObjLOD', 'GXLoadTexObj'}
        self.assertEqual(gate_unit('port_pbrfx', source, ARCHIVE_ABI.keys()), (source, names, set()))
        unrelated, checked, blocked = gate_unit('unknown', source, ARCHIVE_ABI.keys())
        self.assertEqual(blocked, names)
        self.assertFalse(checked)
        self.assertNotEqual(unrelated, source)
        with self.assertRaisesRegex(ValueError, 'フィールドまたは呼出順'):
            gate_unit('port_pbrfx', source.replace('%struct.TexObj', '%struct.GXTexObj'), ARCHIVE_ABI.keys())

    def test_depth_texture_keeps_the_renderer_alias_local_to_the_hsd_pair(self):
        original = '''declare void @GXInitTexObj(ptr, ptr, i16 zeroext, i16 zeroext, i32, i32, i32, i8 zeroext)
declare void @GXLoadTexObj(ptr, i32)
define void @HSD_EraseRect(ptr %texobj, ptr %image) {
  call void @GXInitTexObj(ptr noundef %texobj, ptr %image, i16 zeroext 4, i16 zeroext 4, i32 17, i32 1, i32 1, i8 zeroext 0)
  call void @GXLoadTexObj(ptr noundef %texobj, i32 0)
  ret void
}
'''
        exports = ARCHIVE_ABI.keys() | {DEPTH_MAP}
        result, checked, blocked = gate_unit(DEPTH_UNIT, original, exports)
        self.assertEqual(checked, set(DEPTH_TARGETS.values()))
        self.assertFalse(blocked)
        for name, target in DEPTH_TARGETS.items():
            self.assertEqual(result.count('@' + target + '('), 2)
            self.assertNotIn('@' + name + '(', result)
        self.assertEqual(gate_unit('other', original, exports)[2], DEPTH_TARGETS.keys())
        self.assertEqual(gate_unit(DEPTH_UNIT, original, exports - {DEPTH_MAP})[2], DEPTH_TARGETS.keys())
        for changed in (
            original.replace('HSD_EraseRect', 'other'), original.replace('ptr noundef %texobj, i32 0)', 'ptr null, i32 0)'),
            original.replace('  call void @GXLoadTexObj(ptr noundef %texobj, i32 0)\n', ''),
        ):
            with self.subTest(source=changed), self.assertRaisesRegex(ValueError, '深度テクスチャー'):
                gate_unit(DEPTH_UNIT, changed, exports)

    def test_pixel_sync_requires_the_renderer_implementation(self):
        original = 'declare void @GXPixModeSync()\n  call void @GXPixModeSync()\n'
        self.assertEqual(gate_unit('fixture', original, ALLOWED.keys()), (original, set(), set()))
        exports = ALLOWED.keys() | {PIXEL_SYNC_TARGET}
        result, checked, blocked = gate_unit('fixture', original, exports)
        self.assertEqual(result, original.replace('@GXPixModeSync(', '@' + PIXEL_SYNC_TARGET + '('))
        self.assertEqual(checked, {PIXEL_SYNC_TARGET})
        self.assertEqual(blocked, set())
        with self.assertRaisesRegex(ValueError, 'ABIが一致しません'):
            gate_unit('fixture', original.replace('()', '(i32)'), exports)

    def test_copy_and_clear_use_the_guest_bridge(self):
        source = '''declare void @GXCopyDisp(ptr, i8 zeroext)
declare void @GXSetCopyClear(i32, i32)
declare void @orre_sms_GXCopyDisp(ptr, i8 zeroext)
declare void @GXSetCopyFilter(i8 zeroext, ptr, i8 zeroext, ptr)
define void @copy(ptr %xfb) {
  call void @GXSetCopyClear(i32 1122867, i32 16777215)
  call void @GXSetCopyFilter(i8 zeroext 0, ptr null, i8 zeroext 0, ptr null)
  call void @GXCopyDisp(ptr %xfb, i8 zeroext 1)
  call void @orre_sms_GXCopyDisp(ptr %xfb, i8 zeroext 1)
  ret void
}
'''
        result, checked, blocked = gate_unit('fixture', source, ARCHIVE_ABI.keys())
        self.assertIn('@orre_gc6e01_GXCopyDisp(ptr %xfb, i8 zeroext 1)', result)
        self.assertIn('@orre_gc6e01_GXSetCopyClear(i32 1122867, i32 16777215)', result)
        self.assertIn('call void @orre_gc6e01_GXSetCopyFilter(i8 zeroext 0, ptr null, i8 zeroext 0, ptr null)', result)
        self.assertEqual(checked, {'orre_gc6e01_GXCopyDisp', 'orre_gc6e01_GXSetCopyClear',
                                   'orre_gc6e01_GXSetCopyFilter'})
        self.assertEqual(blocked, {'orre_sms_GXCopyDisp'})
        self.assertIn('@orre_gc6e01_unbound_orre_sms_GXCopyDisp(ptr %xfb', result)

    def test_copy_bridge_calls_the_native_color_aggregate_abi(self):
        ir = '''define void @orre_gc6e01_GXSetCopyClear(i32 %rgba, i32 %depth) {
  %color = zext i32 %rgba to i64
  call void @orre_sms_GXSetCopyClear(i64 %color, i32 %depth)
  ret void
}
define void @orre_gc6e01_GXCopyDisp(ptr %xfb, i8 zeroext %clear) {
  call void @orre_sms_GXCopyDisp(ptr %xfb, i8 zeroext %clear)
  ret void
}
define void @orre_gc6e01_GXCopyTex(ptr %image, i8 zeroext %clear) {
  call void @GXCopyTex(ptr %image, i8 zeroext %clear)
  ret void
}
define void @orre_gc6e01_GXSetCopyFilter(i8 zeroext %aa, ptr %pattern, i8 zeroext %vf, ptr %taps) {
  call void @orre_sms_GXSetCopyFilter(i8 zeroext 0, ptr null, i8 zeroext %vf, ptr %taps)
  ret void
}
'''
        check_copy_bridge(ir)
        with self.assertRaisesRegex(ValueError, '描画ABIと一致しません'):
            check_copy_bridge(ir.replace('GXSetCopyClear(i64 %color', 'GXSetCopyClear(i32 %rgba'))

    def test_only_exact_copy_state_calls_forward_to_renderer_namespace(self):
        source = '''declare void @GXSetDispCopySrc(i16 zeroext, i16 zeroext, i16 zeroext, i16 zeroext)
declare void @GXSetDispCopyDst(i16 zeroext, i16 zeroext)
declare i32 @GXSetDispCopyYScale(float)
declare void @GXSetCopyClamp(i32)
declare void @GXSetCopyFilter(i8 zeroext, ptr, i8 zeroext, ptr)
define i32 @copy_settings() {
  call void @GXSetDispCopySrc(i16 zeroext 0, i16 zeroext 0, i16 zeroext 640, i16 zeroext 480)
  call void @GXSetDispCopyDst(i16 zeroext 640, i16 zeroext 480)
  %lines = call i32 @GXSetDispCopyYScale(float 1.0)
  call void @GXSetCopyClamp(i32 3)
  call void @GXSetCopyFilter(i8 zeroext 0, ptr null, i8 zeroext 0, ptr null)
  ret i32 %lines
}
'''
        result, checked, blocked = gate_unit('fixture', source, ALLOWED.keys())
        names = ('GXSetDispCopySrc', 'GXSetDispCopyDst', 'GXSetDispCopyYScale', 'GXSetCopyClamp')
        expected = {'orre_sms_' + name for name in names} | {'orre_gc6e01_GXSetCopyFilter'}
        self.assertEqual(checked, expected)
        self.assertFalse(blocked)
        for name in names:
            self.assertEqual(result.count('@orre_sms_' + name + '('), 2)
            self.assertNotIn('@' + name + '(', result)
        self.assertIn('call void @orre_gc6e01_GXSetCopyFilter(', result)
        with self.assertRaisesRegex(ValueError, 'ABIが一致しません'):
            gate_unit('fixture', source.replace('GXSetDispCopySrc(i16 zeroext 0', 'GXSetDispCopySrc(i16 0'), ALLOWED.keys())

    def test_only_typed_native_calls_retain_archive_names(self):
        source = '''declare void @GXSetCullMode(i32)
declare void @GXSetAlphaUpdate(i8 zeroext)
declare ptr @GXInit(ptr, i32)
declare void @orre_sms_GXSetDrawDoneCallback(ptr)
@texture_init = global ptr @"GXInitTexObj"
define void @setup(ptr %p) {
  call void @GXSetCullMode(i32 1)
  call void @GXSetAlphaUpdate(i8 zeroext 1)
  %fifo = call ptr @GXInit(ptr %p, i32 65536)
  call void @orre_sms_GXSetDrawDoneCallback(ptr %p)
  ret void
}
'''
        exports = ALLOWED.keys() | {'GXInit', 'orre_sms_GXSetDrawDoneCallback', 'GXInitTexObj'}
        result, checked, blocked = gate_unit('fixture', source, exports)
        self.assertEqual(checked, {'GXSetCullMode', 'GXSetAlphaUpdate'})
        self.assertEqual(blocked, {'GXInit', 'orre_sms_GXSetDrawDoneCallback', 'GXInitTexObj'})
        self.assertIn('@orre_gc6e01_unbound_GXInit(ptr %p', result)
        self.assertIn('global ptr @orre_gc6e01_unbound_GXInitTexObj', result)
        self.assertIn('call void @orre_gc6e01_unbound_orre_sms_GXSetDrawDoneCallback(ptr %p)', result)
        self.assertIn('call void @GXSetCullMode(i32 1)', result)
        self.assertIn('call void @GXSetAlphaUpdate(i8 zeroext 1)', result)
        with self.assertRaisesRegex(ValueError, 'ABIが一致しません'):
            gate_unit('fixture', source.replace('GXSetCullMode(i32 1)', 'GXSetCullMode(i64 1)'), exports)
        with self.assertRaisesRegex(ValueError, 'ABIが一致しません'):
            gate_unit('fixture', source + '@fn = global ptr @GXSetCullMode\n', exports)

    def test_local_symbols_survive_and_externally_defined_collisions_are_rejected(self):
        for head in ('define void @GXSetCullMode(i32 %x) {\n  ret void\n}\n',
                     '@GXSetCullMode = global i32 0\n'):
            with self.subTest(head=head), self.assertRaisesRegex(ValueError, '定義が重複しています'):
                gate_unit('fixture', head, ALLOWED.keys())
        local = 'define internal void @GXSetCullMode(i32 %x) {\n  ret void\n}\n'
        self.assertEqual(gate_unit('fixture', local, ALLOWED.keys()), (local, set(), set()))

    def test_pinned_provider_declarations_are_rechecked(self):
        provider = '\n'.join(binding_ir(name, signature, 'fixture', signature)
                             for name, signature in ARCHIVE_ABI.items())
        check_provider_signatures(provider)
        with self.assertRaisesRegex(ValueError, '提供元のABIが一致しません'):
            check_provider_signatures(provider.replace('define void @GXSetCullMode(i32', 'define void @GXSetCullMode(i64'))
        with self.assertRaisesRegex(ValueError, '提供元が不足しています'):
            check_provider_signatures(provider.replace('@GXSetCullMode(', '@GXSetCullMode_alternate('))

    @patch('colosseum_gx_archive.subprocess.check_output')
    def test_nm_keeps_only_guest_gx_symbols(self, nm):
        nm.return_value = 'library(member):\n_GXInit\n_orre_sms_GXSetCopyClear\n_GXPC_Init\n___GXinBegin\n'
        self.assertEqual(gx_symbols([Path('library')], '-gUj'), {'GXInit', 'orre_sms_GXSetCopyClear', '__GXinBegin'})
        nm.assert_called_once_with(['xcrun', '--sdk', 'iphoneos', 'nm', '-arch', 'arm64', '-gUj', Path('library')], text=True)

    @patch('colosseum_gx_archive.gx_symbols')
    def test_final_object_scan_rejects_unapproved_archive_intersections(self, read_symbols):
        with tempfile.TemporaryDirectory() as directory:
            archive = Path(directory) / 'renderer.a'
            archive.write_bytes(b'fixture')
            report = {'archive_sha256': hashlib.sha256(b'fixture').hexdigest(), 'quarantined_gx_imports': ['GXInit']}
            exports = {'GXInit', 'GXSetCullMode'}
            read_symbols.side_effect = (exports, {'GXSetCullMode'}, exports, {'GXInit'}, exports, {'GXSetDispCopySrc'})
            verify_archive_imports([Path('original.o')], archive, report)
            with self.assertRaisesRegex(ValueError, '照合を経ない原作GX参照'):
                verify_archive_imports([Path('original.o')], archive, report)
            with self.assertRaisesRegex(ValueError, '照合を経ない原作GX参照.*GXSetDispCopySrc'):
                verify_archive_imports([Path('original.o')], archive, report)
            archive.write_bytes(b'changed')
            with self.assertRaisesRegex(ValueError, 'アーカイブが変更されました'):
                verify_archive_imports([Path('original.o')], archive, report)
