"""固定版XDの、単位内の原作データ参照と型を配列で宣言した関数アドレスを解決する。"""
FUNCTION_ARRAY_REFS = {
    'game/menuPocketTool.cpp': {'winMsgDraw': 0x80116BD4},
    'game/pxdvs/app/fight/fightTrainerAi.cpp': {'fightTrainerAiWazaSelectDefensePokemon': 0x802D9E84},
}


def data_references(symbols, report, source_path):
    # パッチがextern宣言へ変えたファイル内データも、その単位のローカル表から解決する。
    known = {**symbols['data'], **symbols.get('locals', {}).get(source_path, {}), **report.get('extern', {})}
    # この2宣言は元ソースでu8[]だが、呼出先へ関数のアドレスを渡す用途。
    # 対応する.textシンボルの固定アドレスを照合し、ネイティブ関数を偽データとして生成しない。
    for name, expected in FUNCTION_ARRAY_REFS.get(source_path, {}).items():
        if symbols['funcs'].get(name) != expected:
            raise ValueError('固定版XDの関数アドレスが一致しません: ' + name)
        known[name] = expected
    return known
